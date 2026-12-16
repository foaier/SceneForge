#include "projectpackagemanifest.h"
#include "projectpackagecontrol.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include <cmath>
#include <limits>

namespace sceneforge::project {

bool isSafePackageRelativePath(const QString& value, QString* normalizedPath)
{
    QString path = value;
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const auto cleaned = QDir::cleanPath(path);
    if (path.trimmed().isEmpty() || QFileInfo(path).isAbsolute()
        || cleaned == QStringLiteral(".") || cleaned == QStringLiteral("..")
        || cleaned.startsWith(QStringLiteral("../")) || cleaned.startsWith(QLatin1Char('/'))
        || cleaned.contains(QLatin1Char(':'))) return false;
    *normalizedPath = cleaned;
    return true;
}

bool readProjectPackageManifest(const QString& packageRoot,
                                ProjectPackageManifest* manifest, QString* error,
                                const ProjectPackageControl* control)
{
    *manifest = {};
    const auto fail = [error](const QString& message) {
        if (error) *error = message;
        return false;
    };
    const auto checkpoint = [&](const QString& phase, int percent) {
        if (control && control->progress) control->progress(phase, percent);
        return !(control && control->cancelled && control->cancelled())
            || fail(QStringLiteral("资料包预览已取消。"));
    };
    if (!checkpoint(QStringLiteral("读取资料包清单"), 0)) return false;
    const QFileInfo info(QDir(packageRoot).filePath(QStringLiteral("manifest.json")));
    QFile file(info.filePath());
    if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("无法读取资料包清单，或清单不是普通文件。"));
    QByteArray bytes;
    QCryptographicHash digest(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const auto chunk = file.read(qMin(qint64(1024 * 1024), kMaximumPackageManifestBytes + 1 - bytes.size()));
        if (chunk.isEmpty() || file.error() != QFileDevice::NoError
            || bytes.size() + chunk.size() > kMaximumPackageManifestBytes)
            return fail(QStringLiteral("资料包清单读取失败或超过 64 MiB 上限。"));
        bytes.append(chunk);
        digest.addData(chunk);
        if (!checkpoint(QStringLiteral("读取资料包清单"),
                static_cast<int>(100 * bytes.size() / qMax(qint64(bytes.size()), file.size())))) return false;
    }
    // JSON 解析是单次操作，取消在进入和返回时检查；文件读取与记录校验可逐块取消。
    if (!checkpoint(QStringLiteral("解析资料包清单"), -1)) return false;
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(bytes, &parseError);
    if (!checkpoint(QStringLiteral("校验清单结构"), -1)) return false;
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail(QStringLiteral("资料包清单格式无效。"));
    const auto object = document.object();
    const auto records = object.value(QStringLiteral("files")).toArray();
    const auto version = object.value(QStringLiteral("version")).toInt();
    if (object.value(QStringLiteral("format")) != QStringLiteral("sceneforge-project-package")
        || version < 1 || version > 2
        || QUuid::fromString(object.value(QStringLiteral("sourceProjectId")).toString()).isNull()
        || object.value(QStringLiteral("sourceProjectName")).toString().trimmed().isEmpty()
        || records.isEmpty() || records.size() > 100000)
        return fail(QStringLiteral("资料包版本、身份或文件清单无效。"));
    if (object.contains(QStringLiteral("includes")) && !object.value(QStringLiteral("includes")).isObject())
        return fail(QStringLiteral("资料包内容范围格式无效。"));
    const auto includes = object.value(QStringLiteral("includes")).toObject();
    for (auto it = includes.begin(); it != includes.end(); ++it) {
        if (!checkpoint(QStringLiteral("校验清单结构"), -1)) return false;
        if (!it.value().isBool()) return fail(QStringLiteral("资料包内容范围必须为明确的选项。"));
    }
    if (object.contains(QStringLiteral("sourceDocuments"))
        && !object.value(QStringLiteral("sourceDocuments")).isArray())
        return fail(QStringLiteral("资料包文档来源清单格式无效。"));
    if (object.contains(QStringLiteral("languageScope"))) {
        const auto scope = object.value(QStringLiteral("languageScope"));
        if (!scope.isObject() || !scope.toObject().value(QStringLiteral("restricted")).isBool()
            || !scope.toObject().value(QStringLiteral("languages")).isArray()
            || !scope.toObject().value(QStringLiteral("mixedLanguageHistoryIncluded")).isBool())
            return fail(QStringLiteral("资料包语言范围清单格式无效。"));
        for (const auto& language : scope.toObject().value(QStringLiteral("languages")).toArray())
            if (!language.isString() || language.toString().trimmed().isEmpty())
                return fail(QStringLiteral("资料包语言范围包含无效语言。"));
    }

    QSet<QString> paths;
    if (object.contains(QStringLiteral("sequenceScope"))) {
        const auto scope = object.value(QStringLiteral("sequenceScope"));
        if (!scope.isObject() || !scope.toObject().value(QStringLiteral("restricted")).isBool()
            || !scope.toObject().value(QStringLiteral("versionIds")).isArray())
            return fail(QStringLiteral("资料包剪辑版本范围无效。"));
        QSet<QString> versions;
        for (const auto& id : scope.toObject().value(QStringLiteral("versionIds")).toArray()) {
            if (!id.isString() || QUuid::fromString(id.toString()).isNull() || versions.contains(id.toString()))
                return fail(QStringLiteral("资料包剪辑版本范围包含无效或重复身份。"));
            versions.insert(id.toString());
        }
    }
    qint64 total = 0;
    const QRegularExpression digestPattern(QStringLiteral("^[0-9a-f]{64}$"));
    qsizetype checked = 0;
    for (const auto& value : records) {
        if (!checkpoint(QStringLiteral("校验清单文件记录"), static_cast<int>(100 * checked++ / records.size()))) return false;
        const auto record = value.toObject();
        QString path;
        const auto sizeValue = record.value(QStringLiteral("size"));
        const auto size = sizeValue.toDouble(-1);
        if (!value.isObject() || !isSafePackageRelativePath(record.value(QStringLiteral("path")).toString(), &path)
            || !sizeValue.isDouble() || size < 0 || size > 9007199254740991.0 || std::floor(size) != size
            || !digestPattern.match(record.value(QStringLiteral("sha256")).toString()).hasMatch())
            return fail(QStringLiteral("资料包文件清单包含无效路径、大小或校验值。"));
#ifdef Q_OS_WIN
        const auto identity = path.toCaseFolded();
#else
        const auto identity = path;
#endif
        if (paths.contains(identity)) return fail(QStringLiteral("资料包文件清单包含重复路径。"));
        paths.insert(identity);
        const auto length = static_cast<qint64>(size);
        if (length > std::numeric_limits<qint64>::max() - total)
            return fail(QStringLiteral("资料包文件总大小超出可支持范围。"));
        total += length;
    }
    if (!paths.contains(QStringLiteral("project.sqlite")))
        return fail(QStringLiteral("资料包不包含作品数据库。"));
    if (!checkpoint(QStringLiteral("校验清单文件记录"), 100)) return false;
    *manifest = {object, QString::fromLatin1(digest.result().toHex()), total};
    if (error) error->clear();
    return true;
}

} // 命名空间 sceneforge::project
