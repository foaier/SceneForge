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
    if (contents.usesMediaAllowlist() && !inspectPackageMediaScope(project.path, contents, &languageMediaPaths, error)) return {};
    if (contents.media && !inspectMedia(project.path, contents.storyAndScript, contents.visualReferences, &files,
        contents.usesMediaAllowlist(), languageMediaPaths, &mediaBytes, error, cancelled, progress)) return {};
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
    rows.append(contents.subtitles && contents.storyAndScript ? QStringLiteral("纳入字幕轨与字幕文件") : QStringLiteral("排除字幕轨与字幕文件"));
    rows.append(contents.sounds && contents.storyAndScript ? QStringLiteral("纳入独立声音、配音候选与剪辑声音轨") : QStringLiteral("排除独立声音、配音候选与剪辑声音轨；视频内嵌声音保留"));
    rows.append(contents.notes ? QStringLiteral("纳入剪辑注释") : QStringLiteral("排除剪辑注释"));
    rows.append(contents.sourceReport ? QStringLiteral("附加所选内容的来源清单报告") : QStringLiteral("不附加来源清单报告"));
    rows.append(contents.rightsReport ? QStringLiteral("附加所选内容的授权汇总报告（用户声明与系统观察分开）") : QStringLiteral("不附加授权汇总报告"));
    rows.append(contents.checkReport ? QStringLiteral("附加检查报告；范围包报告需重新检查") : QStringLiteral("不附加检查报告"));
    rows.append(QStringLiteral("报告选项控制附加文档；保留对象的可编辑权利资料仍随作品数据库保存。限定内容范围时仅保留所选对象的当前权利与最小来源事实，排除混合范围的旧检查正文。"));
    rows.append(!contents.editSequences || !contents.versions || !contents.storyAndScript || !contents.storyboard
        ? QStringLiteral("排除实际剪辑版本") : contents.restrictSequenceVersions
            ? QStringLiteral("实际剪辑版本范围：%1 份（再按语言与依赖筛选）").arg(contents.sequenceVersionIds.size())
            : QStringLiteral("纳入符合范围的全部实际剪辑版本"));
    if (contents.usesMediaAllowlist()) rows.append(QStringLiteral("范围包排除未登记旁车及旧打包提示文件；细分范围包清除混合类别修改历史，并为保留剪辑重建当前状态历史。"));
    if (contents.restrictLanguages) {
        QStringList selected = contents.languages;
        selected.removeDuplicates();
        rows.append(selected.isEmpty() ? QStringLiteral("语言范围：未选择语言，语言相关正文与媒体均排除")
            : QStringLiteral("语言范围：%1").arg(selected.join(QStringLiteral("、"))));
        rows.append(QStringLiteral("语言范围包会清除混合语言编辑历史，排除导入原件、未登记旁车和上次打包提示文件；剪辑版本会移除无语言标记的图卡、注释、组、制作记录和同步标记，并重建当前状态历史。"));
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
    QSqlQuery revision(db);
    if (!revision.exec(QStringLiteral("SELECT updated_at FROM project_info WHERE singleton=1")) || !revision.next()) {
        *error = QStringLiteral("无法读取作品数据库修订标记，不能确认资料包预览。");
        return {};
    }
    const QString databaseRevision = revision.value(0).toString();
    QSqlQuery historyStamp(db);
    if (!historyStamp.exec(QStringLiteral("SELECT COUNT(*),COALESCE(MAX(rowid),0) FROM content_history")) || !historyStamp.next()) {
        *error = QStringLiteral("无法核验资料包历史与交付设置修订。"); return {};
    }
    QSqlQuery schemaVersion(db);
    if (!schemaVersion.exec(QStringLiteral("PRAGMA user_version")) || !schemaVersion.next()) {
        *error = QStringLiteral("无法读取作品数据库版本，不能确认资料包预览。");
        return {};
    }
    const QJsonObject signature{{QStringLiteral("project"), project.id},
        {QStringLiteral("savedAt"), project.lastSavedAt.toMSecsSinceEpoch()},
        {QStringLiteral("rows"), QJsonArray::fromStringList(rows)},
        {QStringLiteral("restrictLanguages"), contents.restrictLanguages},
        {QStringLiteral("languages"), QJsonArray::fromStringList(contents.languages)},
        {QStringLiteral("subtitles"), contents.subtitles}, {QStringLiteral("sounds"), contents.sounds},
        {QStringLiteral("notes"), contents.notes}, {QStringLiteral("editSequences"), contents.editSequences},
        {QStringLiteral("sourceReport"), contents.sourceReport}, {QStringLiteral("rightsReport"), contents.rightsReport}, {QStringLiteral("checkReport"), contents.checkReport},
        {QStringLiteral("restrictSequenceVersions"), contents.restrictSequenceVersions},
        {QStringLiteral("sequenceVersionIds"), QJsonArray::fromStringList(contents.sequenceVersionIds)},
        {QStringLiteral("sources"), sources}, {QStringLiteral("visualSources"), visualSources}, {QStringLiteral("files"), files},
        {QStringLiteral("databaseRevision"), databaseRevision},
        {QStringLiteral("historyCount"), historyStamp.value(0).toLongLong()},
        {QStringLiteral("historyRow"), historyStamp.value(1).toLongLong()},
        {QStringLiteral("databaseSchemaVersion"), schemaVersion.value(0).toInt()}};
    const auto token = QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(signature).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
    if (inspectionCancelled(cancelled, error)) return {};
    return {{QStringLiteral("projectId"), project.id}, {QStringLiteral("rows"), rows},
        {QStringLiteral("sources"), sources.toVariantList()}, {QStringLiteral("warnings"), warnings},
        {QStringLiteral("mediaCount"), files.size()}, {QStringLiteral("mediaBytes"), mediaBytes},
        {QStringLiteral("token"), token}};
}

} // 命名空间 sceneforge::project
