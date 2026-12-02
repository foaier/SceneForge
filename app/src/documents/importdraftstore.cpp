#include "importdraftstore.h"
#include "importsourcearchive.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

namespace sceneforge::documents {
namespace {
constexpr qint64 maxDraftBytes = 32 * 1024 * 1024;
bool regularPath(const QString& directory, const QString& name)
{
    const QFileInfo info(QDir(directory).filePath(name));
    return !info.isSymLink() && (!info.exists() || (info.isFile()
        && QFileInfo(info.canonicalFilePath()).absolutePath() == directory));
}
QJsonObject readDraft(const QString& directory)
{
    if (directory.isEmpty() || !regularPath(directory, QStringLiteral("draft.json"))) return {};
    QFile file(QDir(directory).filePath(QStringLiteral("draft.json")));
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxDraftBytes) return {};
    const auto bytes = file.read(maxDraftBytes);
    if (file.error() != QFileDevice::NoError || !file.atEnd()) return {};
    return QJsonDocument::fromJson(bytes).object();
}
}

QString ImportDraftStore::directory(const QString& library, const QString& id, bool create)
{
    const auto uuid = QUuid::fromString(id);
    const auto root = QFileInfo(library).canonicalFilePath();
    if (root.isEmpty() || uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id) return {};
    auto current = root;
    for (const auto& part : {QStringLiteral(".sceneforge-import-drafts"), id}) {
        const auto path = QDir(current).filePath(part);
        if (!QFileInfo::exists(path) && create && !QDir().mkdir(path)) return {};
        const QFileInfo info(path);
        if (!info.isDir() || info.isSymLink() || info.isJunction()
            || QFileInfo(info.canonicalFilePath()).absolutePath() != current) return {};
        current = info.canonicalFilePath();
    }
    return current;
}

bool ImportDraftStore::save(const QString& library, const ScriptImport& input, QString* error)
{
    const auto path = directory(library, input.id, true);
    if (path.isEmpty() || !regularPath(path, QStringLiteral("draft.json"))) {
        *error = QStringLiteral("无法保存导入草稿，请检查资料库目录。");
        return false;
    }
    QString relative;
    if (!archiveImportSource(path, input, &relative, error)) return false;
    const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"id", input.id},
        {"projectId", input.projectId}, {"episodeId", input.episodeId},
        {"targetFingerprint", input.targetFingerprint}, {"sourceName", input.sourceName},
        {"format", input.format}, {"sha256", input.sha256}, {"newProject", input.newProject},
        {"projectTitle", input.projectTitle}, {"projectType", input.projectType},
        {"episodePlan", QJsonArray::fromVariantList(input.episodePlan)},
        {"blocks", QJsonArray::fromVariantList(input.blocks)},
        {"warnings", QJsonArray::fromVariantList(input.warnings)}}).toJson(QJsonDocument::Compact);
    QSaveFile file(QDir(path).filePath(QStringLiteral("draft.json")));
    if (bytes.size() > maxDraftBytes || !file.open(QIODevice::WriteOnly)
        || file.write(bytes) != bytes.size() || !file.commit()) {
        *error = QStringLiteral("导入校正尚未保存，请检查空间和权限后重试暂存。");
        return false;
    }
    return true;
}

bool ImportDraftStore::load(const QString& library, const QString& id, ScriptImport* input, QString* error)
{
    const auto path = directory(library, id, false);
    const auto object = readDraft(path);
    if (object.value("version").toInt() != 1 || object.value("id").toString() != id
        || !object.value("blocks").isArray() || object.value("blocks").toArray().isEmpty()
        || object.value("blocks").toArray().size() > 5000 || !object.value("episodePlan").isArray()
        || object.value("episodePlan").toArray().isEmpty() || object.value("episodePlan").toArray().size() > 500) {
        *error = QStringLiteral("导入草稿损坏或版本不受支持；原件仍保留在资料库中。");
        return false;
    }
    ScriptImport result;
    result.id = id;
    result.projectId = object.value("projectId").toString();
    result.episodeId = object.value("episodeId").toString();
    result.targetFingerprint = object.value("targetFingerprint").toString();
    result.sourceName = object.value("sourceName").toString();
    result.format = object.value("format").toString();
    result.sha256 = object.value("sha256").toString();
    result.newProject = object.value("newProject").toBool();
    result.projectTitle = object.value("projectTitle").toString();
    result.projectType = object.value("projectType").toString();
    result.episodePlan = object.value("episodePlan").toArray().toVariantList();
    result.blocks = object.value("blocks").toArray().toVariantList();
    result.warnings = object.value("warnings").toArray().toVariantList();
    if (QUuid::fromString(result.projectId).isNull()
        || (result.format != QStringLiteral("docx") && result.format != QStringLiteral("pdf")
            && result.format != QStringLiteral("fountain") && result.format != QStringLiteral("fdx"))) {
        *error = QStringLiteral("导入草稿身份或格式无效。");
        return false;
    }
    ImportRecord record;
    record.relativePath = QStringLiteral("media/originals/script-imports/%1/original.%2").arg(id, result.format);
    record.sha256 = result.sha256;
    result.temporarySource = verifiedImportSource(path, record);
    if (result.temporarySource.isEmpty()) {
        *error = QStringLiteral("草稿原件缺失或摘要不一致，无法恢复。");
        return false;
    }
    *input = result;
    return true;
}

QVariantList ImportDraftStore::list(const QString& library)
{
    QVariantList result;
    if (library.isEmpty()) return result;
    const QDir root(QDir(library).filePath(QStringLiteral(".sceneforge-import-drafts")));
    for (const auto& id : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        const auto path = directory(library, id, false);
        if (path.isEmpty() || !QFileInfo::exists(QDir(path).filePath(QStringLiteral("draft.json")))) continue;
        const auto object = readDraft(path);
        if (object.isEmpty()) {
            result.append(QVariantMap{{"id", id}, {"sourceName", QStringLiteral("无法读取的导入草稿")},
                {"projectTitle", QStringLiteral("可尝试恢复查看原因，或放弃草稿")}, {"newProject", false}});
            continue;
        }
        result.append(QVariantMap{{"id", id}, {"sourceName", object.value("sourceName").toString()},
            {"projectTitle", object.value("projectTitle").toString()},
            {"projectId", object.value("projectId").toString()}, {"newProject", object.value("newProject").toBool()}});
    }
    return result;
}

bool ImportDraftStore::discard(const QString& library, const QString& id, QString* error)
{
    const auto path = directory(library, id, false);
    if (path.isEmpty() || !regularPath(path, QStringLiteral("draft.json"))) {
        *error = QStringLiteral("无法定位导入草稿，未删除任何文件。");
        return false;
    }
    // 只移除受控清单；原件保守保留，避免递归删除可被外部替换的目录。
    const auto manifest = QDir(path).filePath(QStringLiteral("draft.json"));
    if (QFileInfo::exists(manifest) && !QFile::remove(manifest)) {
        *error = QStringLiteral("无法移除暂存记录，请检查目录权限。");
        return false;
    }
    return true;
}

} // 命名空间 sceneforge::documents
