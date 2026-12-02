#include "importsourcearchive.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QUuid>

namespace sceneforge::documents {
namespace {

QString containedPath(const QString& rootPath, const QString& relative, bool create)
{
    const QString root = QFileInfo(rootPath).canonicalFilePath();
    if (root.isEmpty() || QDir::isAbsolutePath(relative) || relative.contains(QLatin1Char('\\')))
        return {};
    auto current = root;
    const auto parts = relative.split(QLatin1Char('/'));
    for (int i = 0; i < parts.size(); ++i) {
        const auto& part = parts[i];
        if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral("..")
            || part.contains(QLatin1Char(':'))) return {};
        current = QDir(current).filePath(part);
        if (i < parts.size() - 1 && create && !QFileInfo::exists(current) && !QDir().mkdir(current))
            return {};
        const QFileInfo info(current);
        if (info.isSymLink()) return {};
        if (info.exists()) {
            const auto canonical = QDir::fromNativeSeparators(info.canonicalFilePath());
            if (!canonical.startsWith(QDir::fromNativeSeparators(root) + QLatin1Char('/'), Qt::CaseInsensitive))
                return {};
        } else if (i < parts.size() - 1 || !create) {
            return {};
        }
    }
    return current;
}

QByteArray readSource(const QString& path)
{
    if (path.isEmpty()) return {};
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly) || source.size() <= 0 || source.size() > 32 * 1024 * 1024)
        return {};
    const auto data = source.read(32 * 1024 * 1024);
    return source.error() == QFileDevice::NoError && source.atEnd() ? data : QByteArray();
}

} // 匿名命名空间

bool archiveImportSource(const QString& projectPath, const ScriptImport& input,
                         QString* relativePath, QString* error)
{
    const auto id = QUuid::fromString(input.id);
    if (id.isNull() || id.toString(QUuid::WithoutBraces) != input.id
        || (input.format != QStringLiteral("docx") && input.format != QStringLiteral("pdf")
            && input.format != QStringLiteral("fountain") && input.format != QStringLiteral("fdx"))) {
        *error = QStringLiteral("导入记录身份或格式无效。");
        return false;
    }
    const auto bytes = readSource(input.temporarySource);
    if (bytes.isEmpty() || QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) != input.sha256) {
        *error = QStringLiteral("导入原件快照缺失或已变化，请重新选择文件。");
        return false;
    }
    *relativePath = QStringLiteral("media/originals/script-imports/%1/original.%2").arg(input.id, input.format);
    const auto path = containedPath(projectPath, *relativePath, true);
    if (path.isEmpty()) {
        *error = QStringLiteral("无法在作品内保存导入原件，请检查目录权限。");
        return false;
    }
    if (QFileInfo::exists(path)) {
        // 数据库提交失败后的重试可复用同一份已核验副本；绝不覆盖不同内容。
        if (readSource(path) == bytes) return true;
        *error = QStringLiteral("导入原件位置已被其他内容占用，已有文件已保留。");
        return false;
    }
    // 同目录临时文件写完后发布；rename 拒绝覆盖并发出现的目标，失败自动清理临时文件。
    QTemporaryFile destination(QFileInfo(path).absolutePath() + QStringLiteral("/.source-XXXXXX"));
    if (!destination.open() || destination.write(bytes) != bytes.size() || !destination.flush()) {
        *error = QStringLiteral("保存导入原件失败；剧本保持不变，可修复目录后重试。");
        return false;
    }
    destination.close();
    if (!destination.rename(path)) {
        if (readSource(path) == bytes) return true;
        *error = QStringLiteral("无法发布导入原件；目标可能被占用或目录不可写，已有文件已保留：") + destination.errorString();
        return false;
    }
    destination.setAutoRemove(false);
    return true;
}

QString verifiedImportSource(const QString& projectPath, const ImportRecord& record)
{
    if (!record.relativePath.startsWith(QStringLiteral("media/originals/script-imports/"))) return {};
    const auto path = containedPath(projectPath, record.relativePath, false);
    const auto bytes = readSource(path);
    if (bytes.isEmpty() || QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) != record.sha256)
        return {};
    return path;
}

bool restoreImportSource(const QString& projectPath, const ImportRecord& record,
                         const QString& sourcePath, QString* error)
{
    const auto format = QFileInfo(record.relativePath).suffix();
    const auto expected = QStringLiteral("media/originals/script-imports/%1/original.%2")
                              .arg(record.id, format);
    if (record.relativePath != expected) {
        *error = QStringLiteral("导入记录的原件位置无效，未写入任何文件。");
        return false;
    }
    ScriptImport input;
    input.id = record.id;
    input.format = format;
    input.sha256 = record.sha256;
    input.temporarySource = sourcePath;
    QString storedRelative;
    if (!archiveImportSource(projectPath, input, &storedRelative, error)) {
        if (error->contains(QStringLiteral("快照缺失或已变化"))) {
            *error = QStringLiteral("所选文件无法读取、超过 32 MiB 或与最初导入的内容不一致；请选择同一份原件。文件名可以不同。");
        }
        return false;
    }
    return true;
}

} // 命名空间 sceneforge::documents
