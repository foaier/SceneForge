#include "projectpackageinspection.h"
#include "projectpackagemanifest.h"
#include "visualasset.h"
#include <QSqlRecord>

#include "../documents/documentimportstore.h"
#include "../documents/importsourcearchive.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSet>
#include <QUuid>

#include <algorithm>

namespace sceneforge::project {
namespace {

// 查询连接离开作用域后再注销，避免仍有查询持有连接。
class InspectionConnection final {
public:
    InspectionConnection() : m_name(QUuid::createUuid().toString()) {}
    ~InspectionConnection() { QSqlDatabase::removeDatabase(m_name); }
    QSqlDatabase open(const QString& root) const
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
        db.setDatabaseName(QDir(root).filePath(QStringLiteral("project.sqlite")));
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1500"));
        db.open();
        return db;
    }
private:
    QString m_name;
};

bool collectSources(const QSqlDatabase& db, const QString& root, bool includeMedia,
                    QJsonArray* sources, QString* error,
                    const std::function<bool()>& cancelled = {},
                    const std::function<void(const QString&, int)>& progress = {})
{
    *sources = {};
    if (!db.tables().contains(QStringLiteral("document_imports"))) return true;
    QList<documents::ImportRecord> records;
    if (!documents::loadImportRecords(db, &records, error)) return false;
    for (const auto& record : records) {
        if (cancelled && cancelled()) {
            *error = QStringLiteral("资料包操作已取消。");
            return false;
        }
        QString status = QStringLiteral("omitted_media");
        if (includeMedia) {
            const QFileInfo file(QDir(root).filePath(record.relativePath));
            if (!file.exists() && !file.isSymLink()) {
                status = QStringLiteral("missing");
            } else if (documents::verifiedImportSource(root, record).isEmpty()) {
                *error = QStringLiteral("导入原件无法核验：%1。请修复原件或取消纳入媒体后重新预览。")
                             .arg(record.sourceName);
                return false;
            } else {
                status = QStringLiteral("included");
            }
        }
        sources->append(QJsonObject{
            {QStringLiteral("importId"), record.id},
            {QStringLiteral("sourceName"), record.sourceName},
            {QStringLiteral("relativePath"), record.relativePath},
            {QStringLiteral("sha256"), record.sha256},
            {QStringLiteral("status"), status}
        });
        if (progress) progress(QStringLiteral("核验导入原件"),
            static_cast<int>(100 * sources->size() / records.size()));
    }
    return true;
}

QJsonObject fileStamp(const QFileInfo& info, const QString& relative)
{
    return {{QStringLiteral("path"), relative}, {QStringLiteral("size"), info.size()},
            {QStringLiteral("modified"), info.lastModified().toMSecsSinceEpoch()}};
}

bool inspectionCancelled(const std::function<bool()>& cancelled, QString* error)
{
    if (!cancelled || !cancelled()) return false;
    *error = QStringLiteral("资料包操作已取消。");
    return true;
}

bool inspectMedia(const QString& root, bool includeScriptSources, bool includeVisualSources, QJsonArray* stamps,
                  bool restrictLanguages, const QSet<QString>& allowedPaths,
                  qint64* bytes, QString* error, const std::function<bool()>& cancelled,
                  const std::function<void(const QString&, int)>& progress)
{
    QStringList files;
    if (progress) progress(QStringLiteral("扫描媒体目录"), -1);
    for (const auto& name : {QStringLiteral("originals"), QStringLiteral("generated"), QStringLiteral("derived")}) {
        const QString directory = QDir(root).filePath(QStringLiteral("media/") + name);
        const QFileInfo parent(QDir(root).filePath(QStringLiteral("media")));
        const QFileInfo info(directory);
        if (parent.isSymLink() || info.isSymLink()) {
            *error = QStringLiteral("媒体目录包含链接，请整理后重新预览。");
            return false;
        }
        if (!info.exists()) continue;
        if (!info.isDir() || !info.isReadable()) {
            *error = QStringLiteral("无法读取媒体目录：") + directory;
            return false;
        }
        QDirIterator entries(directory, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                             QDirIterator::Subdirectories);
        while (entries.hasNext()) {
            if (inspectionCancelled(cancelled, error)) return false;
            entries.next();
            const auto entry = entries.fileInfo();
            const auto relative = QDir(root).relativeFilePath(entry.absoluteFilePath());
            QString normalizedRelative = relative;
            normalizedRelative.replace(QLatin1Char('\\'), QLatin1Char('/'));
            if (restrictLanguages && (normalizedRelative == QStringLiteral("media/originals/script-imports")
                || normalizedRelative.startsWith(QStringLiteral("media/originals/script-imports/"))
                || !allowedPaths.contains(normalizedRelative))) continue;
            if (!includeScriptSources && (relative == QStringLiteral("media/originals/script-imports")
                || relative.startsWith(QStringLiteral("media/originals/script-imports/")))) continue;
            if (!includeScriptSources && (relative == QStringLiteral("media/originals/dialogue-audio")
                || relative.startsWith(QStringLiteral("media/originals/dialogue-audio/"))
                || relative == QStringLiteral("media/originals/sound-audio")
                || relative.startsWith(QStringLiteral("media/originals/sound-audio/")))) continue;
            if (!includeVisualSources && (relative == QStringLiteral("media/originals/visual-assets")
                || relative.startsWith(QStringLiteral("media/originals/visual-assets/")))) continue;
            if (entry.isSymLink() || (!entry.isDir() && !entry.isFile()) || !entry.isReadable()) {
                *error = QStringLiteral("媒体包含不可读取的文件、链接或特殊条目：") + relative;
                return false;
            }
            if (entry.isFile()) files.append(relative);
            if (files.size() > 99998) {
                *error = QStringLiteral("媒体文件过多，请减少纳入范围后重试。");
                return false;
            }
        }
    }
    std::sort(files.begin(), files.end());
    if (progress) progress(QStringLiteral("检查媒体文件"), files.isEmpty() ? 100 : 0);
    for (const auto& relative : files) {
        if (inspectionCancelled(cancelled, error)) return false;
        const QFileInfo info(QDir(root).filePath(relative));
        auto stamp = fileStamp(info, relative);
        // 预览不全量读取大型媒体；实际复制后仍对每个输出文件计算完整摘要。
        if (info.size() <= 1024 * 1024) {
            QFile file(info.absoluteFilePath());
            QCryptographicHash hash(QCryptographicHash::Sha256);
            if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) {
                *error = QStringLiteral("无法读取媒体文件：") + relative;
                return false;
            }
            stamp.insert(QStringLiteral("sha256"), QString::fromLatin1(hash.result().toHex()));
        }
        stamps->append(stamp);
        *bytes += info.size();
        if (progress) progress(QStringLiteral("检查媒体文件"),
            static_cast<int>(100 * stamps->size() / files.size()));
    }
    return true;
}

bool languageSelected(const QString& language, const ProjectPackageContents& contents)
{
    if (!contents.restrictLanguages) return true;
    const QString key = language.trimmed().toCaseFolded();
    if (key.isEmpty()) return false;
    for (const auto& selected : contents.languages)
        if (!selected.trimmed().isEmpty() && selected.trimmed().toCaseFolded() == key) return true;
    return false;
}

void collectAssetIds(const QJsonValue& value, QSet<QString>* ids)
{
    if (value.isArray()) {
        for (const auto& child : value.toArray()) collectAssetIds(child, ids);
        return;
    }
    if (!value.isObject()) return;
    const auto object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if ((it.key() == QStringLiteral("assetId") || it.key() == QStringLiteral("audioAssetId")
                || it.key() == QStringLiteral("mediaAssetId")) && it.value().isString())
            ids->insert(it.value().toString());
        collectAssetIds(it.value(), ids);
    }
}

bool inspectLanguageMediaPaths(const QSqlDatabase& db, const ProjectPackageContents& contents,
                               QSet<QString>* paths, QString* error)
{
    if (!contents.restrictLanguages) return true;
    QSet<QString> audioIds;
    if (contents.storyAndScript && db.tables().contains(QStringLiteral("dialogue_lines"))) {
        QSqlQuery lines(db);
        if (!lines.exec(QStringLiteral("SELECT data_json FROM dialogue_lines"))) { *error = QStringLiteral("无法检查所选语言的对白素材。") ; return false; }
        while (lines.next()) {
            const auto document = QJsonDocument::fromJson(lines.value(0).toString().toUtf8());
            if (!document.isObject()) { *error = QStringLiteral("对白语言快照损坏，无法预览资料包。") ; return false; }
            const auto line = document.object();
            if (!languageSelected(line.value(QStringLiteral("language")).toString(), contents)) continue;
            if (!contents.versions && !line.value(QStringLiteral("sourceVersionId")).toString().isEmpty()) continue;
            for (const auto& candidate : line.value(QStringLiteral("audioCandidates")).toArray())
                audioIds.insert(candidate.toObject().value(QStringLiteral("assetId")).toString());
        }
    }
    if (contents.storyAndScript && db.tables().contains(QStringLiteral("sound_cues"))) {
        QSqlQuery cues(db);
        if (!cues.exec(QStringLiteral("SELECT data_json FROM sound_cues"))) { *error = QStringLiteral("无法检查所选语言的声音素材。") ; return false; }
        while (cues.next()) {
            const auto document = QJsonDocument::fromJson(cues.value(0).toString().toUtf8());
            if (!document.isObject()) { *error = QStringLiteral("声音条目语言快照损坏，无法预览资料包。") ; return false; }
            const auto cue = document.object();
            const auto language = cue.value(QStringLiteral("language")).toString();
            if (!language.isEmpty() && !languageSelected(language, contents)) continue;
            for (const auto& candidate : cue.value(QStringLiteral("candidates")).toArray())
                audioIds.insert(candidate.toObject().value(QStringLiteral("assetId")).toString());
        }
    }
    if (contents.storyAndScript && contents.storyboard && contents.versions && contents.visualReferences
        && db.tables().contains(QStringLiteral("edit_sequence_versions"))) {
        QSqlQuery sequences(db);
        if (!sequences.exec(QStringLiteral("SELECT data_json FROM edit_sequence_versions"))) { *error = QStringLiteral("无法检查语言剪辑媒体。") ; return false; }
        while (sequences.next()) {
            const auto document = QJsonDocument::fromJson(sequences.value(0).toString().toUtf8());
            if (!document.isObject()) { *error = QStringLiteral("剪辑版本快照损坏，无法预览资料包。") ; return false; }
            if (languageSelected(document.object().value(QStringLiteral("language")).toString(), contents))
                collectAssetIds(document.object(), &audioIds);
        }
    }
    if (contents.storyboard && db.tables().contains(QStringLiteral("shot_media_assets"))) {
        QSqlQuery shots(db);
        if (!shots.exec(QStringLiteral("SELECT asset_id,usage FROM shot_media_assets"))) { *error = QStringLiteral("无法检查镜头媒体关联。") ; return false; }
        while (shots.next()) {
            const auto usage = shots.value(1).toString();
            if (usage != QStringLiteral("dialogue") && usage != QStringLiteral("narration"))
                audioIds.insert(shots.value(0).toString());
        }
    }
    if (db.tables().contains(QStringLiteral("media_assets"))) {
        QSqlQuery assets(db);
        if (!assets.exec(QStringLiteral("SELECT asset_id,media_type,relative_path FROM media_assets"))) { *error = QStringLiteral("无法检查语言范围媒体清单。") ; return false; }
        while (assets.next()) {
            const auto type = assets.value(1).toString();
            if ((type == QStringLiteral("audio") || type == QStringLiteral("subtitle"))
                && !audioIds.contains(assets.value(0).toString())) continue;
            const auto path = assets.value(2).toString().replace(QLatin1Char('\\'), QLatin1Char('/'));
            if (isSafePackageRelativePath(path, nullptr)) paths->insert(path);
        }
    }
    if (contents.visualReferences && db.tables().contains(QStringLiteral("visual_references"))) {
        QSqlQuery references(db);
        if (!references.exec(QStringLiteral("SELECT assets_json FROM visual_references"))) { *error = QStringLiteral("无法检查图片来源媒体。") ; return false; }
        while (references.next()) {
            const auto document = QJsonDocument::fromJson(references.value(0).toString().toUtf8());
            if (!document.isArray()) { *error = QStringLiteral("图片来源清单损坏，无法预览资料包。") ; return false; }
            for (const auto& item : document.array()) {
                const auto path = item.toObject().value(QStringLiteral("path")).toString().replace(QLatin1Char('\\'), QLatin1Char('/'));
                if (isSafePackageRelativePath(path, nullptr)) paths->insert(path);
            }
        }
    }
    return true;
}

} // 匿名命名空间

bool inspectPackageSources(const QString& root, bool includeMedia, QJsonArray* sources, QString* error,
                           const std::function<bool()>& cancelled)
{
    QString ignoredError;
    if (error == nullptr) error = &ignoredError;
    InspectionConnection connection;
    auto db = connection.open(root);
    if (!db.isOpen()) {
        *error = QStringLiteral("无法读取资料包的文档来源记录。");
        return false;
    }
    return collectSources(db, root, includeMedia, sources, error, cancelled);
}

QStringList packageSourceWarnings(const QJsonArray& sources)
{
    QStringList warnings;
    for (const auto& value : sources) {
        const auto source = value.toObject();
        const auto status = source.value(QStringLiteral("status")).toString();
        if (status == QStringLiteral("missing")) {
            warnings.append(QStringLiteral("导入原件缺失：%1（%2）；仅保留已导入的文字和校正记录。")
                .arg(source.value(QStringLiteral("sourceName")).toString(),
                     source.value(QStringLiteral("relativePath")).toString()));
        } else if (status == QStringLiteral("omitted_media")) {
            warnings.append(QStringLiteral("未纳入导入原件：%1；仅保留已导入的文字和校正记录。")
                .arg(source.value(QStringLiteral("sourceName")).toString()));
        }
    }
    return warnings;
}

bool inspectPackageVisualSources(const QString& root, bool includeMedia,
    QJsonArray* sources, QString* error, const std::function<bool()>& cancelled)
{
    QString ignored;
    if (!error) error = &ignored;
    *sources = {};
    InspectionConnection connection;
    auto db = connection.open(root);
    if (!db.isOpen()) { *error = QStringLiteral("无法核验图片来源数据库。"); return false; }
    if (!db.record(QStringLiteral("visual_references")).contains(QStringLiteral("assets_json"))) return true;
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT reference_id,assets_json FROM visual_references ORDER BY reference_id"))) {
        *error = QStringLiteral("无法读取图片来源。"); return false;
    }
    while (query.next()) {
        const auto data = QJsonDocument::fromJson(query.value(1).toString().toUtf8());
        if (!data.isArray() || !validateVisualAssets(data.array(), error)) return false;
        for (const auto& value : data.array()) {
            if (cancelled && cancelled()) { *error = QStringLiteral("图片来源核验已取消。"); return false; }
            auto item = value.toObject();
            item.insert("referenceId", query.value(0).toString());
            QString status = QStringLiteral("omitted_media");
            if (includeMedia) {
                const auto path = QDir(root).filePath(item.value("path").toString());
                if (!QFileInfo::exists(path) && !QFileInfo(path).isSymLink()) status = QStringLiteral("missing");
                else if (visualAssetFile(root, item.toVariantMap()).isEmpty()) {
                    *error = QStringLiteral("图片摘要不一致或文件不可访问：") + item.value("source").toString(); return false;
                } else status = QStringLiteral("included");
            }
            item.insert("fileStatus", status);
            sources->append(item);
        }
    }
    return true;
}

QVariantMap inspectProjectPackage(const ProjectInfo& project, const ProjectPackageContents& contents,
                                  QString* error, const std::function<bool()>& cancelled,
                                  const std::function<void(const QString&, int)>& progress)
{
    QString ignoredError;
    if (error == nullptr) error = &ignoredError;
    error->clear();
    if (progress) progress(QStringLiteral("统计作品内容"), -1);
    if (inspectionCancelled(cancelled, error)) return {};
    InspectionConnection connection;
    auto db = connection.open(project.path);
    if (!db.isOpen()) {
        *error = QStringLiteral("无法读取作品以预览资料包范围。");
        return {};
    }
    QVariantMap counts;
    const QList<QPair<QString, QString>> queries{
        {QStringLiteral("episodes"), QStringLiteral("SELECT COUNT(*) FROM episodes")},
        {QStringLiteral("scenes"), QStringLiteral("SELECT COUNT(*) FROM scenes")},
        {QStringLiteral("blocks"), QStringLiteral("SELECT COUNT(*) FROM script_blocks")},
        {QStringLiteral("bible"), QStringLiteral("SELECT COUNT(*) FROM bible_items")},
        {QStringLiteral("shots"), QStringLiteral("SELECT COUNT(*) FROM shots")},
        {QStringLiteral("references"), QStringLiteral("SELECT COUNT(*) FROM visual_references")},
        {QStringLiteral("versions"), QStringLiteral("SELECT COUNT(*) FROM script_versions")}
    };
    for (const auto& [key, sql] : queries) {
        if (inspectionCancelled(cancelled, error)) return {};
        QSqlQuery query(db);
        if (!query.exec(sql) || !query.next()) {
            *error = QStringLiteral("无法统计资料包内容，请检查作品后重试。");
            return {};
        }
        counts.insert(key, query.value(0));
    }
    QJsonArray sources;
    QJsonArray visualSources;
    if (contents.visualReferences && !inspectPackageVisualSources(project.path, contents.media, &visualSources, error, cancelled)) return {};
    if (progress) progress(QStringLiteral("核验导入原件"), -1);
    if (inspectionCancelled(cancelled, error)) return {};
    if (contents.storyAndScript && !contents.restrictLanguages
        && !collectSources(db, project.path, contents.media, &sources, error, cancelled, progress)) return {};
    QJsonArray files;
    qint64 mediaBytes = 0;
    QSet<QString> languageMediaPaths;
    if (contents.restrictLanguages && !inspectLanguageMediaPaths(db, contents, &languageMediaPaths, error)) return {};
    if (contents.media && !inspectMedia(project.path, contents.storyAndScript, contents.visualReferences, &files,
        contents.restrictLanguages, languageMediaPaths, &mediaBytes, error, cancelled, progress)) return {};
    if (progress) progress(QStringLiteral("汇总参考来源与范围"), -1);
    if (inspectionCancelled(cancelled, error)) return {};
    QStringList rows{QStringLiteral("剧集结构：%1 集（保留作品与集的基本身份）").arg(counts.value(QStringLiteral("episodes")).toInt())};
    rows.append(contents.storyAndScript
        ? (contents.restrictLanguages
            ? QStringLiteral("纳入故事与剧本：按所选语言筛选剧本版本、对白、字幕、配音设定和声音记录")
            : QStringLiteral("纳入故事与剧本：%1 场、%2 段正文、%3 份导入记录")
                .arg(counts.value(QStringLiteral("scenes")).toInt()).arg(counts.value(QStringLiteral("blocks")).toInt()).arg(sources.size()))
        : QStringLiteral("排除故事与剧本、导入记录及其原件"));
    rows.append(contents.creativeBible ? QStringLiteral("纳入创作圣经：%1 条设定").arg(counts.value(QStringLiteral("bible")).toInt()) : QStringLiteral("排除创作圣经"));
    rows.append(contents.storyboard ? QStringLiteral("纳入分镜：%1 条").arg(counts.value(QStringLiteral("shots")).toInt()) : QStringLiteral("排除分镜"));
    rows.append(contents.visualReferences ? QStringLiteral("纳入视觉参考：%1 条、图片来源记录 %2 条").arg(counts.value(QStringLiteral("references")).toInt()).arg(visualSources.size()) : QStringLiteral("排除视觉参考与其图片"));
    if (!contents.visualReferences)
        rows.append(QStringLiteral("若剪辑版本或其历史使用了图片、或将图片登记为替代素材，将同时排除剪辑版本及剪辑历史，避免留下不完整的图片来源关系。"));
    rows.append(contents.versions && contents.storyAndScript
        ? QStringLiteral("纳入剧本版本：%1 份，以及所选范围的修改历史").arg(counts.value(QStringLiteral("versions")).toInt())
        : QStringLiteral("排除剧本版本与修改历史"));
    if (contents.restrictLanguages) {
        QStringList selected = contents.languages;
        selected.removeDuplicates();
        rows.append(selected.isEmpty() ? QStringLiteral("语言范围：未选择语言，语言相关正文与媒体均排除")
            : QStringLiteral("语言范围：%1").arg(selected.join(QStringLiteral("、"))));
        rows.append(QStringLiteral("语言范围包会清除混合语言的编辑历史、导入原件和未登记旁车；所选剪辑版本仅重建当前状态历史。"));
    } else {
        rows.append(QStringLiteral("语言范围：全部语言"));
    }
    rows.append(contents.media ? QStringLiteral("纳入媒体：%1 个文件，约 %2 MiB（不含数据库体积）").arg(files.size()).arg(mediaBytes / 1048576.0, 0, 'f', 2) : QStringLiteral("排除媒体文件"));
    QStringList warnings = packageSourceWarnings(sources);
    if (contents.restrictLanguages && contents.storyAndScript)
        warnings.append(QStringLiteral("语言范围包不含未按语言标注的导入原件和混合语言修改历史。"));
    for (const auto& value : visualSources) {
        const auto item = value.toObject();
        if (item.value("fileStatus") != QStringLiteral("included")) warnings.append(QStringLiteral("图片未随包提供（缺失或已排除媒体）：") + item.value("source").toString());
        if (item.value("rightsStatus") == QStringLiteral("unknown")) warnings.append(QStringLiteral("图片授权待确认：") + item.value("source").toString());
    }
    if (contents.creativeBible) {
        QSqlQuery references(db);
        if (!references.exec(QStringLiteral("SELECT references_json FROM bible_items ORDER BY item_id"))) {
            *error = QStringLiteral("无法读取创作圣经的参考来源。");
            return {};
        }
        while (references.next()) {
            if (inspectionCancelled(cancelled, error)) return {};
            const auto items = QJsonDocument::fromJson(references.value(0).toString().toUtf8()).array();
            for (const auto& item : items) {
                warnings.append(QStringLiteral("参考来源仅按文字保留，不自动复制或下载：%1")
                    .arg(item.toObject().value(QStringLiteral("source")).toString()));
            }
        }
    }
    QJsonArray databaseStamps;
    for (const auto& name : {QStringLiteral("project.sqlite"), QStringLiteral("project.sqlite-wal"), QStringLiteral("project.sqlite-journal")}) {
        const QFileInfo info(QDir(project.path).filePath(name));
        if (info.exists()) databaseStamps.append(fileStamp(info, name));
    }
    const QJsonObject signature{{QStringLiteral("project"), project.id},
        {QStringLiteral("savedAt"), project.lastSavedAt.toMSecsSinceEpoch()},
        {QStringLiteral("rows"), QJsonArray::fromStringList(rows)},
        {QStringLiteral("restrictLanguages"), contents.restrictLanguages},
        {QStringLiteral("languages"), QJsonArray::fromStringList(contents.languages)},
        {QStringLiteral("sources"), sources}, {QStringLiteral("visualSources"), visualSources}, {QStringLiteral("files"), files},
        {QStringLiteral("database"), databaseStamps}};
    const auto token = QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(signature).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
    if (inspectionCancelled(cancelled, error)) return {};
    return {{QStringLiteral("projectId"), project.id}, {QStringLiteral("rows"), rows},
        {QStringLiteral("sources"), sources.toVariantList()}, {QStringLiteral("warnings"), warnings},
        {QStringLiteral("mediaCount"), files.size()}, {QStringLiteral("mediaBytes"), mediaBytes},
        {QStringLiteral("token"), token}};
}

} // 命名空间 sceneforge::project
