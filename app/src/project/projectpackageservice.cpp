#include "editsequencestore.h"
#include "projectpackageservice.h"
#include "dialoguelinestore.h"
#include "soundcuestore.h"
#include "subtitletrackstore.h"
#include "projectpackageinspection.h"
#include "projectpackagemanifest.h"
#include "projectpackagecontrol.h"
#include "../platform/librarypathvalidator.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>
#include <QTemporaryDir>
#include <algorithm>

namespace sceneforge::project {
namespace {

constexpr int kPackageVersion = 2;
const QString kPackageManifest = QStringLiteral("manifest.json");
const QString kPackageNoticeFile = QStringLiteral(".sceneforge-package-notice.txt");

void assignError(QString* destination, const QString& message)
{
    if (destination != nullptr) {
        *destination = message;
    }
}

QString escapedSqlString(const QString& value)
{
    QString escaped = value;
    escaped.replace(QLatin1Char('\''), QStringLiteral("''"));
    return QStringLiteral("'") + escaped + QLatin1Char('\'');
}

bool sanitizeStoryboardVersionHistory(QSqlDatabase& database,
                                     const ProjectPackageContents& contents,
                                     QString* error)
{
    QSqlQuery select(database);
    if (!select.exec(QStringLiteral(
            "SELECT revision_id, snapshot_json FROM content_history "
            "WHERE scope_type='storyboard_version'"))) {
        assignError(error, QStringLiteral("无法读取分镜路线版本：") + select.lastError().text());
        return false;
    }
    QList<QPair<QString, QString>> updates;
    while (select.next()) {
        const QString id = select.value(0).toString();
        const auto document = QJsonDocument::fromJson(select.value(1).toString().toUtf8());
        if (!document.isObject()) {
            assignError(error, QStringLiteral("资料包中的分镜路线版本无法解析，已中止导出。"));
            return false;
        }
        QJsonObject snapshot = document.object();
        if (!contents.storyboard) continue;
        QJsonArray shots = snapshot.value(QStringLiteral("shots")).toArray();
        for (qsizetype index = 0; index < shots.size(); ++index) {
            QJsonObject shot = shots.at(index).toObject();
            if (!contents.storyAndScript) shot.insert(QStringLiteral("scriptBlockIds"), QJsonArray{});
            if (!contents.creativeBible) shot.insert(QStringLiteral("bibleItemIds"), QJsonArray{});
            shots.replace(index, shot);
        }
        snapshot.insert(QStringLiteral("shots"), shots);
        if (!contents.visualReferences)
            snapshot.insert(QStringLiteral("visualReferenceLinks"), QJsonArray{});
        updates.append({id, QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact))});
    }
    select.finish();
    if (!contents.storyboard) {
        QSqlQuery remove(database);
        if (!remove.exec(QStringLiteral("DELETE FROM content_history WHERE scope_type='storyboard_version'"))) {
            assignError(error, QStringLiteral("无法从资料包中排除分镜路线版本：")
                               + remove.lastError().text());
            return false;
        }
        return true;
    }
    for (const auto& [id, snapshot] : updates) {
        QSqlQuery update(database);
        update.prepare(QStringLiteral(
            "UPDATE content_history SET snapshot_json=? WHERE revision_id=? AND scope_type='storyboard_version'"));
        update.addBindValue(snapshot);
        update.addBindValue(id);
        if (!update.exec()) {
            assignError(error, QStringLiteral("无法筛选分镜路线版本中的排除内容：")
                               + update.lastError().text());
            return false;
        }
    }
    return true;
}

bool hashFile(const QString& path, QString* digest, qint64* size, QString* errorMessage,
              const std::function<bool(qint64)>& checkpoint = {})
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        assignError(errorMessage, QStringLiteral("无法读取资料包文件：") + path);
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 totalSize = 0;
    while (!file.atEnd()) {
        if (checkpoint && !checkpoint(0)) return false;
        const QByteArray data = file.read(1024 * 1024);
        if (data.isEmpty() && file.error() != QFileDevice::NoError) {
            assignError(errorMessage, QStringLiteral("读取资料包文件失败：") + path);
            return false;
        }
        hash.addData(data);
        totalSize += data.size();
        if (checkpoint && !checkpoint(data.size())) return false;
    }
    *digest = QString::fromLatin1(hash.result().toHex());
    *size = totalSize;
    return true;
}

bool appendFileRecord(const QString& path,
                      const QString& relativePath,
                      QJsonArray* files,
                      QString* errorMessage,
                      const std::function<bool(qint64)>& checkpoint = {})
{
    QString digest;
    qint64 size = 0;
    if (!hashFile(path, &digest, &size, errorMessage, checkpoint)) {
        return false;
    }
    files->append(QJsonObject{
        {QStringLiteral("path"), relativePath},
        {QStringLiteral("sha256"), digest},
        {QStringLiteral("size"), size}
    });
    return true;
}

bool copyPackageFile(const QString& source, const QString& destination,
                     const std::function<bool(qint64)>& checkpoint, QString* error)
{
    QFile input(source);
    QFile output(destination);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        assignError(error, QStringLiteral("无法读写资料包文件：") + destination);
        return false;
    }
    while (!input.atEnd()) {
        if (checkpoint && !checkpoint(0)) return false;
        const auto bytes = input.read(1024 * 1024);
        if ((bytes.isEmpty() && input.error() != QFileDevice::NoError)
            || output.write(bytes) != bytes.size()) {
            assignError(error, QStringLiteral("复制资料包文件失败：") + destination);
            return false;
        }
        if (checkpoint && !checkpoint(bytes.size())) return false;
    }
    if (!output.flush()) {
        assignError(error, QStringLiteral("无法完成资料包文件写入：") + destination);
        return false;
    }
    return true;
}

bool copyMediaDirectory(const QString& sourceRoot,
                        const QString& packageRoot,
                        QJsonArray* files,
                        QString* errorMessage,
                        bool includeScriptSources,
                        bool includeVisualSources,
                        const std::function<bool(qint64)>& checkpoint = {})
{
    const QStringList mediaDirectories = {
        QStringLiteral("media/originals"),
        QStringLiteral("media/generated"),
        QStringLiteral("media/derived")
    };
    for (const QString& relativeDirectory : mediaDirectories) {
        const QString sourceDirectory = QDir(sourceRoot).filePath(relativeDirectory);
        if (!QFileInfo(sourceDirectory).exists()) {
            continue;
        }
        if (QFileInfo(sourceDirectory).isSymLink()) {
            assignError(errorMessage,
                        QStringLiteral("媒体目录不能是符号链接：") + sourceDirectory);
            return false;
        }
        QDirIterator iterator(sourceDirectory, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                              QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            if (checkpoint && !checkpoint(0)) return false;
            const QString sourcePath = iterator.next();
            const QFileInfo sourceInfo(sourcePath);
            const QString relativePath = QDir(sourceRoot).relativeFilePath(sourcePath)
                                             .replace(QLatin1Char('\\'), QLatin1Char('/'));
            if (!includeScriptSources && (relativePath == QStringLiteral("media/originals/script-imports")
                || relativePath.startsWith(QStringLiteral("media/originals/script-imports/")))) continue;
            if (!includeScriptSources && (relativePath == QStringLiteral("media/originals/dialogue-audio")
                || relativePath.startsWith(QStringLiteral("media/originals/dialogue-audio/"))
                || relativePath == QStringLiteral("media/originals/sound-audio")
                || relativePath.startsWith(QStringLiteral("media/originals/sound-audio/")))) continue;
            if (!includeVisualSources && (relativePath == QStringLiteral("media/originals/visual-assets")
                || relativePath.startsWith(QStringLiteral("media/originals/visual-assets/")))) continue;
            if (sourceInfo.isSymLink() || (!sourceInfo.isFile() && !sourceInfo.isDir())) {
                assignError(errorMessage,
                            QStringLiteral("资料包不支持包含符号链接或特殊文件：")
                                + sourcePath);
                return false;
            }
            if (sourceInfo.isDir()) continue;
            const QString targetPath = QDir(packageRoot).filePath(relativePath);
            if (!QDir().mkpath(QFileInfo(targetPath).absolutePath())
                || !copyPackageFile(sourcePath, targetPath, checkpoint, errorMessage)) {
                assignError(errorMessage,
                            QStringLiteral("无法复制媒体文件到资料包：") + relativePath);
                return false;
            }
            if (!appendFileRecord(targetPath, relativePath, files, errorMessage, checkpoint)) {
                return false;
            }
        }
    }
    return true;
}

bool copyPersistentFiles(const QString& sourceRoot, const QString& packageRoot,
                         QJsonArray* files, QString* errorMessage,
                         const std::function<bool(qint64)>& checkpoint = {})
{
    QDirIterator iterator(sourceRoot,
                          QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        if (checkpoint && !checkpoint(0)) return false;
        iterator.next();
        const QFileInfo info = iterator.fileInfo();
        const QString relative = QDir(sourceRoot).relativeFilePath(info.absoluteFilePath());
        if (info.isSymLink()) {
            assignError(errorMessage, QStringLiteral("作品包含不支持打包的链接：") + relative);
            return false;
        }
        if (info.isDir()) {
            continue;
        }
        if (!info.isFile()) {
            assignError(errorMessage, QStringLiteral("作品包含不支持打包的特殊文件：") + relative);
            return false;
        }
        if (relative == QStringLiteral("project.sqlite")
            || relative.startsWith(QStringLiteral("project.sqlite-"))
            || relative == QStringLiteral(".sceneforge.lock")
            || relative == kPackageNoticeFile
            || relative.startsWith(QStringLiteral("temp/"))
            || relative.startsWith(QStringLiteral("thumbnails/"))) {
            continue;
        }
        const QString destination = QDir(packageRoot).filePath(relative);
        if (!QDir().mkpath(QFileInfo(destination).absolutePath())
            || !copyPackageFile(info.absoluteFilePath(), destination, checkpoint, errorMessage)
            || !appendFileRecord(destination, relative, files, errorMessage, checkpoint)) {
            assignError(errorMessage, QStringLiteral("无法打包作品文件：") + relative);
            return false;
        }
    }
    return true;
}

bool snapshotDatabase(const QString& sourceDatabasePath,
                      const QString& destinationPath,
                      QString* errorMessage)
{
    const QString connectionName = QStringLiteral("package-export-")
                                   + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool success = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        database.setDatabaseName(sourceDatabasePath);
        database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=1500"));
        if (!database.open()) {
            assignError(errorMessage,
                        QStringLiteral("无法打开作品数据库以创建资料包：")
                            + database.lastError().text());
        } else {
            QSqlQuery integrity(database);
            if (!integrity.exec(QStringLiteral("PRAGMA integrity_check"))
                || !integrity.next()
                || integrity.value(0).toString() != QStringLiteral("ok")) {
                assignError(errorMessage, QStringLiteral("作品数据库校验失败，未创建资料包。"));
            } else {
                integrity.finish();
                QSqlQuery snapshot(database);
                if (snapshot.exec(QStringLiteral("VACUUM INTO ")
                                  + escapedSqlString(destinationPath))) {
                    success = true;
                } else {
                    assignError(errorMessage,
                                QStringLiteral("无法生成一致的作品数据库快照：")
                                    + snapshot.lastError().text());
                }
            }
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return success;
}

bool applyPackageContents(const QString& databasePath,
                          const ProjectPackageContents& contents,
                          QString* errorMessage)
{
    const QString connectionName = QStringLiteral("package-filter-")
                                   + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool success = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        database.setDatabaseName(databasePath);
        if (!database.open()) {
            assignError(errorMessage, QStringLiteral("无法打开资料包数据库以筛选内容：")
                                        + database.lastError().text());
        } else {
            QSqlQuery foreignKeys(database);
            if (!foreignKeys.exec(QStringLiteral("PRAGMA foreign_keys=ON"))
                || !database.transaction()) {
                assignError(errorMessage, QStringLiteral("无法开始资料包内容筛选：")
                                            + database.lastError().text());
            } else {
                QString sqlError;
                const auto execute = [&database, &sqlError](const QString& sql) {
                    QSqlQuery query(database);
                    if (query.exec(sql)) {
                        return true;
                    }
                    sqlError = query.lastError().text();
                    return false;
                };
                QString failure;
                if (database.tables().contains(QStringLiteral("dialogue_lines"))) {
                    // 对白含来源快照和译文，必须与排除的剧本/版本一并清除。
                    if (!contents.storyAndScript && !execute(QStringLiteral("DELETE FROM dialogue_lines")))
                        failure = QStringLiteral("无法排除逐句对白：") + sqlError;
                    if (failure.isEmpty() && !contents.versions && !execute(QStringLiteral(
                            "DELETE FROM dialogue_lines WHERE json_extract(data_json,'$.sourceVersionId') <> ''")))
                        failure = QStringLiteral("无法排除版本对白：") + sqlError;
                    if (failure.isEmpty() && !contents.creativeBible && !execute(QStringLiteral(
                            "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.characterId','','$.speakerKind',"
                            "CASE WHEN json_extract(data_json,'$.speakerKind')='character' THEN 'unassigned' "
                            "ELSE json_extract(data_json,'$.speakerKind') END)")))
                        failure = QStringLiteral("无法排除对白角色关联：") + sqlError;
                    if (failure.isEmpty() && !sanitizeDialogueAudioForPackage(database, contents.creativeBible, contents.storyboard, &failure)) {
                        // 保留具体的筛选错误，交由外层事务回滚。
                    }
                    if (failure.isEmpty() && !contents.storyAndScript && !execute(QStringLiteral(
                            "DELETE FROM media_assets WHERE relative_path LIKE 'media/originals/dialogue-audio/%'")))
                        failure = QStringLiteral("无法排除对白录音原件记录：") + sqlError;
                }
                if (failure.isEmpty() && !sanitizeEditSequencesForPackage(database, contents.storyAndScript, contents.storyboard, contents.versions, &failure, contents.visualReferences)) {
                    // 序列及其历史遵循同一资料范围，失败由外层事务回滚。
                }
                if (failure.isEmpty() && !sanitizeSubtitlesForPackage(database, contents.storyAndScript, contents.creativeBible, contents.storyboard, contents.versions, &failure)) {
                    // 字幕正文和旧确认快照遵循同一资料选择范围，失败由外层事务回滚。
                }
                if (failure.isEmpty() && database.tables().contains(QStringLiteral("sound_cues"))) {
                    if (!contents.storyAndScript) {
                        if (!execute(QStringLiteral("DELETE FROM sound_cues"))
                            || !execute(QStringLiteral("DELETE FROM media_assets WHERE relative_path LIKE 'media/originals/sound-audio/%'")))
                            failure = QStringLiteral("无法排除音乐与音效记录：") + sqlError;
                    } else if (!contents.storyboard && !sanitizeSoundCuesForPackage(database, &failure)) {
                        // 外层事务保留所有筛选失败信息。
                    }
                    if (failure.isEmpty() && !contents.storyboard && !execute(QStringLiteral(
                        "UPDATE content_history SET snapshot_json=json_remove(snapshot_json,'$.soundCues') WHERE scope_type='project'")))
                        failure = QStringLiteral("无法排除声音历史中的镜头关联：") + sqlError;
                }
                // 排除故事或圣经时同时排除声音授权及相关历史，避免人物/用途备注侧漏。
                if (failure.isEmpty() && database.tables().contains(QStringLiteral("voice_authorizations"))
                    && (!contents.storyAndScript || !contents.creativeBible)) {
                    if (!execute(QStringLiteral("DELETE FROM voice_authorizations"))
                        || !execute(QStringLiteral("UPDATE content_history SET snapshot_json=json_remove(snapshot_json,'$.voiceAuthorizations') WHERE scope_type='project'")))
                        failure = QStringLiteral("无法排除声音授权及历史：") + sqlError;
                }
                if (!contents.storyAndScript) {
                    if (!execute(QStringLiteral(
                            "UPDATE creative_brief SET description='', genre='', theme='', "
                            "target_audience='', tone='', target_duration='', language='中文', "
                            "platform_direction='', required_elements='', forbidden_elements='', "
                            "story_development_json='{}' WHERE singleton=1"))
                        || !execute(QStringLiteral(
                            "UPDATE episode_brief SET description='', genre='', theme='', "
                            "target_audience='', tone='', target_duration='', language='中文', "
                            "platform_direction='', required_elements='', forbidden_elements='', "
                            "story_development_json='{}'"))
                        || !execute(QStringLiteral(
                            "UPDATE episode_script_draft SET content=''"))
                        || !execute(QStringLiteral(
                            "DELETE FROM script_blocks WHERE block_id NOT IN "
                            "(SELECT MIN(block_id) FROM script_blocks GROUP BY episode_id)"))
                        || !execute(QStringLiteral(
                            "UPDATE script_blocks SET scene_id=NULL, position=0, "
                            "block_type='action', content='', content_status='draft'"))
                        || !execute(QStringLiteral(
                            "UPDATE scenes SET title='', goal='', conflict_or_turn='', "
                            "target_duration_seconds=0, content_status='draft'"))) {
                        failure = QStringLiteral("无法从资料包中排除故事与剧本内容：")
                                  + sqlError;
                    }
                    // 场次文字属于故事与剧本范围；旧版本数据库尚无此列。
                    if (failure.isEmpty() && database.tables().contains(QStringLiteral("scene_bible_items"))
                        && !execute(QStringLiteral("DELETE FROM scene_bible_items"))) {
                        failure = QStringLiteral("无法从资料包中排除场次设定关联：") + sqlError;
                    }
                    if (failure.isEmpty() && database.record(QStringLiteral("scenes")).contains(QStringLiteral("breakdown_json"))
                        && !execute(QStringLiteral("UPDATE scenes SET breakdown_json='{}'"))) {
                        failure = QStringLiteral("无法从资料包中排除场次信息：") + sqlError;
                    }
                    // 原始文档及校正记录都可能包含被排除的剧本文字。
                    if (failure.isEmpty() && database.tables().contains(QStringLiteral("document_imports"))
                        && !execute(QStringLiteral("DELETE FROM document_imports"))) {
                        failure = QStringLiteral("无法从资料包中排除文档导入记录。");
                    }
                }
                if (failure.isEmpty() && !contents.creativeBible
                    && !execute(QStringLiteral("DELETE FROM bible_items"))) {
                    failure = QStringLiteral("无法从资料包中排除创作圣经：")
                              + sqlError;
                }
                if (failure.isEmpty() && !contents.storyboard
                    && !execute(QStringLiteral("DELETE FROM shots"))) {
                    failure = QStringLiteral("无法从资料包中排除分镜：")
                              + sqlError;
                }
                if (failure.isEmpty() && !contents.visualReferences
                    && !execute(QStringLiteral("DELETE FROM visual_references"))) {
                    failure = QStringLiteral("无法从资料包中排除视觉参考：")
                              + sqlError;
                }

                const bool includeVersions = contents.versions && contents.storyAndScript;
                // 剧集历史也包含分镜/图片来源；排除类别时同步清理其历史字段，避免旁路携带。
                if (failure.isEmpty() && includeVersions && !contents.visualReferences
                    && !execute(QStringLiteral("UPDATE content_history SET snapshot_json=json_remove(snapshot_json,'$.visualReferences') WHERE scope_type='episode'")))
                    failure = QStringLiteral("无法从历史快照排除视觉参考：") + sqlError;
                if (failure.isEmpty() && includeVersions && !contents.storyboard
                    && !execute(QStringLiteral("UPDATE content_history SET snapshot_json=json_remove(snapshot_json,'$.shots') WHERE scope_type='episode'")))
                    failure = QStringLiteral("无法从历史快照排除分镜：") + sqlError;
                if (failure.isEmpty() && !includeVersions
                    && !execute(QStringLiteral("DELETE FROM script_versions"))) {
                    failure = QStringLiteral("无法从资料包中排除版本信息：")
                              + sqlError;
                }
                if (failure.isEmpty() && !includeVersions
                    && !execute(QStringLiteral("DELETE FROM content_history"))) {
                    failure = QStringLiteral("无法从资料包中排除修改历史：")
                              + sqlError;
                }
                if (failure.isEmpty() && includeVersions && !contents.creativeBible
                    && !execute(QStringLiteral(
                        "DELETE FROM content_history WHERE scope_type NOT IN ('scene','script_block','storyboard_version')"))) {
                    failure = QStringLiteral("无法清除未纳入创作圣经的历史快照：")
                              + sqlError;
                }
                // 保留所选场次文字的历史，只清理已排除设定的身份引用。
                if (failure.isEmpty() && includeVersions && !contents.creativeBible
                    && !execute(QStringLiteral("UPDATE content_history SET snapshot_json="
                        "json_remove(snapshot_json,'$.bibleItemIds') WHERE scope_type='scene'"))) {
                    failure = QStringLiteral("无法清理场次历史中的设定关联：") + sqlError;
                }
                if (failure.isEmpty() && includeVersions
                    && !sanitizeStoryboardVersionHistory(database, contents, &failure)) {
                    // 具体失败原因由分镜路线版本筛选函数返回。
                }
                const bool includesAllContent = contents.storyAndScript
                    && contents.creativeBible && contents.storyboard
                    && contents.visualReferences && includeVersions;
                const auto clearExcludedTable = [&](const QString& table) {
                    return !database.tables().contains(table)
                        || execute(QStringLiteral("DELETE FROM ") + table);
                };
                if (failure.isEmpty() && !includesAllContent
                    && (!clearExcludedTable(QStringLiteral("ai_generation_tasks"))
                        || !clearExcludedTable(QStringLiteral("story_impact_findings"))
                        || !clearExcludedTable(QStringLiteral("quality_finding_reviews"))
                        || !clearExcludedTable(QStringLiteral("sequence_review_runs")))) {
                    failure = QStringLiteral("无法清除部分资料包中的过期任务和复核记录：")
                              + sqlError;
                }

                if (failure.isEmpty()) {
                    QSqlQuery integrity(database);
                    if (!integrity.exec(QStringLiteral("PRAGMA integrity_check"))
                        || !integrity.next()
                        || integrity.value(0).toString() != QStringLiteral("ok")) {
                        failure = QStringLiteral("筛选后的资料包数据库完整性检查失败。");
                    }
                }
                if (failure.isEmpty() && database.commit()) {
                    // 筛选只删除逻辑记录仍会留下空闲页；发布前压实资料包副本，避免携带已排除的历史正文。
                    if (execute(QStringLiteral("VACUUM"))) success = true;
                    else assignError(errorMessage, QStringLiteral("无法清理资料包数据库中的已排除内容：") + sqlError);
                } else {
                    if (failure.isEmpty()) {
                        failure = QStringLiteral("无法提交资料包内容筛选：")
                                  + database.lastError().text();
                    }
                    database.rollback();
                    assignError(errorMessage, failure);
                }
            }
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return success;
}

bool validatePackageFile(const QString& packageRoot,
                         const QJsonObject& record,
                         QString* normalizedPath,
                         QString* errorMessage,
                         const std::function<bool(qint64)>& checkpoint = {})
{
    if (!record.value(QStringLiteral("path")).isString()
        || !isSafePackageRelativePath(record.value(QStringLiteral("path")).toString(),
                               normalizedPath)) {
        assignError(errorMessage, QStringLiteral("资料包清单包含不安全的文件路径。"));
        return false;
    }
    const QString canonicalRoot = QFileInfo(packageRoot).canonicalFilePath();
    const QString sourcePath = QDir(packageRoot).filePath(*normalizedPath);
    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.isFile() || sourceInfo.isSymLink()) {
        assignError(errorMessage,
                    QStringLiteral("资料包缺少文件或包含不支持的链接：") + *normalizedPath);
        return false;
    }
    const QString canonicalFile = sourceInfo.canonicalFilePath();
    const QString relativeCanonical = QDir(canonicalRoot).relativeFilePath(canonicalFile);
    if (relativeCanonical == QStringLiteral("..")
        || relativeCanonical.startsWith(QStringLiteral("../"))
        || QFileInfo(relativeCanonical).isAbsolute()) {
        assignError(errorMessage, QStringLiteral("资料包文件路径超出资料包目录。"));
        return false;
    }
    const qint64 expectedSize = record.value(QStringLiteral("size")).toVariant().toLongLong();
    const QString expectedDigest = record.value(QStringLiteral("sha256")).toString();
    QString digest;
    qint64 size = 0;
    if (expectedSize < 0 || expectedDigest.size() != 64
        || !hashFile(canonicalFile, &digest, &size, errorMessage, checkpoint)
        || size != expectedSize || digest != expectedDigest) {
        if (errorMessage != nullptr && errorMessage->isEmpty()) {
            *errorMessage = QStringLiteral("资料包文件校验失败：") + *normalizedPath;
        }
        return false;
    }
    return true;
}

bool rewriteRestoredIdentity(const QString& databasePath,
                             const QString& sourceProjectId,
                             const QString& projectId,
                             const QString& projectName,
                             QString* errorMessage, bool resetArchive)
{
    const QString connectionName = QStringLiteral("package-restore-")
                                   + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool success = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        database.setDatabaseName(databasePath);
        database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=1500"));
        if (!database.open()) {
            assignError(errorMessage,
                        QStringLiteral("无法打开恢复后的作品数据库：")
                            + database.lastError().text());
        } else if (!database.transaction()) {
            assignError(errorMessage,
                        QStringLiteral("无法开始恢复作品副本：") + database.lastError().text());
        } else {
            const QString updatedAt = QDateTime::currentDateTimeUtc()
                                          .toString(Qt::ISODateWithMs);
            QSqlQuery updateInfo(database);
            // 普通恢复沿用旧字段集合；复制来源已迁移到当前版本，才在发布前取消归档。
            updateInfo.prepare(resetArchive ? QStringLiteral(
                "UPDATE project_info SET project_id=?, name=?, updated_at=?, archived=0 WHERE singleton=1")
                : QStringLiteral("UPDATE project_info SET project_id=?, name=?, updated_at=? WHERE singleton=1"));
            updateInfo.addBindValue(projectId);
            updateInfo.addBindValue(projectName);
            updateInfo.addBindValue(updatedAt);
            QSqlQuery updateHistory(database);
            updateHistory.prepare(QStringLiteral(
                "UPDATE content_history SET scope_id=? "
                "WHERE scope_type='project' AND scope_id=?"));
            updateHistory.addBindValue(projectId);
            updateHistory.addBindValue(sourceProjectId);
            // 新作品身份可能改变授权用途范围；保留历史和撤销状态，当前确认需要重新核对。
            QSqlQuery resetVoiceConsent(database);
            const bool consentReady = !database.tables().contains(QStringLiteral("voice_authorizations"))
                || resetVoiceConsent.exec(QStringLiteral("UPDATE voice_authorizations SET data_json=json_set(data_json,'$.confirmedDigest','','$.confirmedAt','')"));
            if (updateInfo.exec() && updateInfo.numRowsAffected() == 1
                && updateHistory.exec() && consentReady) {
                updateInfo.finish();
                updateHistory.finish();
                resetVoiceConsent.finish();
                if (!database.commit()) {
                    assignError(errorMessage,
                                QStringLiteral("无法提交恢复副本身份：")
                                    + database.lastError().text());
                    database.rollback();
                } else {
                QSqlQuery integrity(database);
                success = integrity.exec(QStringLiteral("PRAGMA integrity_check"))
                          && integrity.next()
                          && integrity.value(0).toString() == QStringLiteral("ok");
                if (!success) {
                    assignError(errorMessage,
                                QStringLiteral("恢复后的作品数据库校验失败。"));
                }
                }
            } else {
                assignError(errorMessage,
                            QStringLiteral("无法写入恢复副本身份：")
                                + database.lastError().text());
                database.rollback();
            }
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return success;
}

} // namespace

static bool createPackageInternal(const ProjectInfo& project,
                                  const QString& packagePath,
                                  const ProjectPackageContents& contents,
                                  QString* errorMessage,
                                  bool includePersistentFiles,
                                  const QString& expectedToken = {},
                                  const ProjectPackageControl* control = nullptr,
                                  const std::function<bool(QString*)>& validateBeforePublish = {})
{
    QString ignoredError;
    if (!errorMessage) errorMessage = &ignoredError;
    errorMessage->clear();
    const auto cancelled = [&] {
        if (!control || !control->cancelled || !control->cancelled()) return false;
        *errorMessage = QStringLiteral("资料包创建已取消。");
        return true;
    };
    if (cancelled()) return false;
    QString phase = QStringLiteral("核对打包范围");
    qint64 mediaBytes = 0;
    qint64 processedBytes = 0;
    const auto report = [&](int percent) {
        if (control && control->progress) control->progress(phase, percent);
    };
    const auto checkpoint = [&](qint64 bytes) {
        if (cancelled()) return false;
        processedBytes += bytes;
        report(phase == QStringLiteral("复制并校验媒体") && mediaBytes > 0
            ? static_cast<int>(std::clamp(100.0 * static_cast<double>(processedBytes)
                / (2.0 * static_cast<double>(mediaBytes)), 0.0, 100.0)) : -1);
        return !cancelled();
    };
    report(-1);
    const QString sourceRoot = QFileInfo(project.path).canonicalFilePath();
    const QString targetPath = QDir::cleanPath(QFileInfo(packagePath).absoluteFilePath());
    const QString parentDirectory = QFileInfo(targetPath).absolutePath();
    if (sourceRoot.isEmpty() || !QFileInfo(QDir(sourceRoot).filePath(
                                              QStringLiteral("project.sqlite"))).isFile()
        || packagePath.trimmed().isEmpty() || QFileInfo::exists(targetPath)) {
        assignError(errorMessage,
                    QStringLiteral("资料包目标无效或已存在；作品和现有资料包均已保留。"));
        return false;
    }
    const QString canonicalParent = QFileInfo(parentDirectory).canonicalFilePath();
    if (canonicalParent.isEmpty() || canonicalParent.compare(sourceRoot, Qt::CaseInsensitive) == 0
        || canonicalParent.startsWith(sourceRoot + QLatin1Char('/'), Qt::CaseInsensitive)) {
        assignError(errorMessage, QStringLiteral("资料包必须保存在作品目录之外。"));
        return false;
    }
    const auto previewMatches = [&]() {
        if (cancelled()) return false;
        if (expectedToken.isEmpty() && !control) return true;
        const auto inspected = inspectProjectPackage(project, contents, errorMessage,
            control ? control->cancelled : std::function<bool()>{});
        if (cancelled() || inspected.isEmpty()) return false;
        mediaBytes = inspected.value(QStringLiteral("mediaBytes")).toLongLong();
        if (expectedToken.isEmpty() || inspected.value(QStringLiteral("token")).toString() == expectedToken) return true;
        assignError(errorMessage, QStringLiteral("作品内容或媒体范围已变化，请重新预览资料包后确认。"));
        return false;
    };
    if (!previewMatches()) return false;
    QTemporaryDir stage(targetPath + QStringLiteral(".partial-XXXXXX"));
    if (!stage.isValid()) {
        assignError(errorMessage, QStringLiteral("无法创建资料包临时目录。"));
        return false;
    }
    const QString stagePath = stage.path();
    const auto fail = [&](QString message) {
        if (cancelled()) message = *errorMessage;
        if (!stage.remove()) message += QStringLiteral(" 临时资料包清理失败，请检查：") + stagePath;
        assignError(errorMessage, message);
        return false;
    };
    phase = QStringLiteral("生成作品快照");
    report(-1);
    if (cancelled()) return fail(*errorMessage);
    QJsonArray files;
    const QString databasePath = QDir(stagePath).filePath(QStringLiteral("project.sqlite"));
    if (!snapshotDatabase(QDir(sourceRoot).filePath(QStringLiteral("project.sqlite")),
                          databasePath, errorMessage)) {
        return fail(*errorMessage);
    }
    if (cancelled()) return fail(*errorMessage);
    if (!includePersistentFiles
        && !applyPackageContents(databasePath, contents, errorMessage)) {
        return fail(*errorMessage);
    }
    if (!appendFileRecord(databasePath, QStringLiteral("project.sqlite"), &files, errorMessage, checkpoint))
        return fail(*errorMessage);
    phase = includePersistentFiles ? QStringLiteral("复制并校验持久文件") : QStringLiteral("复制并校验媒体");
    processedBytes = 0;
    report(!includePersistentFiles && mediaBytes > 0 ? 0 : -1);
    if (cancelled()) return fail(*errorMessage);
    if ((includePersistentFiles && !copyPersistentFiles(sourceRoot, stagePath, &files, errorMessage, checkpoint))
        || (!includePersistentFiles && contents.media
            && !copyMediaDirectory(sourceRoot, stagePath, &files, errorMessage, contents.storyAndScript, contents.visualReferences, checkpoint)))
        return fail(*errorMessage);
    phase = QStringLiteral("核验来源与打包范围");
    report(-1);
    if (cancelled()) return fail(*errorMessage);
    const QString existingNoticePath = QDir(sourceRoot).filePath(kPackageNoticeFile);
    if (QFileInfo::exists(existingNoticePath)) {
        const QString packageNoticePath = QDir(stagePath).filePath(kPackageNoticeFile);
        if (!QFileInfo(existingNoticePath).isFile() || QFileInfo(existingNoticePath).isSymLink()
            || !copyPackageFile(existingNoticePath, packageNoticePath, checkpoint, errorMessage)
            || !appendFileRecord(packageNoticePath, kPackageNoticeFile, &files, errorMessage, checkpoint)) {
            return fail(QStringLiteral("无法保留作品中的资料包范围提示。"));
        }
    }

    const bool includeVersions = contents.versions && contents.storyAndScript;

    QJsonArray sourceDocuments;
    QJsonArray visualSources;
    if (!inspectPackageVisualSources(stagePath, contents.media || includePersistentFiles,
        &visualSources, errorMessage, control ? control->cancelled : std::function<bool()>{})) return fail(*errorMessage);
    if (!inspectPackageSources(stagePath, contents.media || includePersistentFiles,
                                &sourceDocuments, errorMessage, control ? control->cancelled : std::function<bool()>{}) || !previewMatches()) {
        return fail(*errorMessage);
    }

    QJsonObject manifest{
        {QStringLiteral("format"), QStringLiteral("sceneforge-project-package")},
        {QStringLiteral("version"), kPackageVersion},
        {QStringLiteral("createdAt"),
         QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {QStringLiteral("sourceProjectId"), project.id},
        {QStringLiteral("sourceProjectName"), project.name},
        {QStringLiteral("sourceProjectType"), project.projectType},
        {QStringLiteral("includes"), QJsonObject{
            {QStringLiteral("storyAndScript"), contents.storyAndScript},
            {QStringLiteral("creativeBible"), contents.creativeBible},
            {QStringLiteral("storyboard"), contents.storyboard},
            {QStringLiteral("visualReferences"), contents.visualReferences},
            {QStringLiteral("versions"), includeVersions},
            {QStringLiteral("media"), contents.media || includePersistentFiles},
            {QStringLiteral("persistentFiles"), includePersistentFiles}
        }},
        {QStringLiteral("files"), files},
        {QStringLiteral("sourceDocuments"), sourceDocuments},
        {QStringLiteral("visualSources"), visualSources}
    };
    phase = QStringLiteral("写入资料包清单");
    report(-1);
    if (cancelled()) return fail(*errorMessage);
    QSaveFile manifestFile(QDir(stagePath).filePath(kPackageManifest));
    const QByteArray manifestBytes = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    if (manifestBytes.size() > kMaximumPackageManifestBytes || files.size() > 100000
        || !manifestFile.open(QIODevice::WriteOnly)
        || manifestFile.write(manifestBytes) != manifestBytes.size()
        || !manifestFile.commit()) {
        return fail(QStringLiteral("无法写入资料包清单。"));
    }
    // 生命周期备份还须复核媒体之外的持久文件，检查通过后才进入不可取消的发布阶段。
    if (validateBeforePublish && !validateBeforePublish(errorMessage)) return fail(*errorMessage);
    if (QFileInfo(parentDirectory).canonicalFilePath() != canonicalParent) {
        return fail(QStringLiteral("资料包目标父目录不存在。"));
    }
    if (cancelled() || (control && control->beginPublish && !control->beginPublish()))
        return fail(QStringLiteral("资料包创建已取消。"));
    phase = QStringLiteral("正在完成打包，暂不可取消");
    report(-1);
    if (!QDir(parentDirectory).rename(QFileInfo(stagePath).fileName(),
                                      QFileInfo(targetPath).fileName())) {
        return fail(QStringLiteral("无法发布资料包；原作品保持不变。"));
    }
    stage.setAutoRemove(false);
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

bool ProjectPackageService::createPackage(const ProjectInfo& project,
                                          const QString& packagePath,
                                          bool includeMedia,
                                          QString* errorMessage,
                                          bool includePersistentFiles,
                                          const ProjectPackageControl* control,
                                          const std::function<bool(QString*)>& validateBeforePublish)
{
    ProjectPackageContents contents;
    contents.media = includeMedia;
    return createPackageInternal(project, packagePath, contents,
                                 errorMessage, includePersistentFiles, {}, control, validateBeforePublish);
}

bool ProjectPackageService::createPackage(const ProjectInfo& project,
                                          const QString& packagePath,
                                          const ProjectPackageContents& contents,
                                          QString* errorMessage,
                                          const QString& expectedToken,
                                          const ProjectPackageControl* control)
{
    return createPackageInternal(project, packagePath, contents, errorMessage, false, expectedToken, control);
}

bool ProjectPackageService::restorePackage(const QString& packagePath,
                                           const QString& libraryRoot,
                                           ProjectInfo* restoredProject,
                                           QString* errorMessage,
                                           const QString& restoredName,
                                           QString* contentsNotice,
                                           const QString& expectedManifestDigest,
                                           const QString& restoredId,
                                           const ProjectPackageControl* control,
                                           bool resetArchive)
{
    const auto cancelled = [&] {
        if (!control || !control->cancelled || !control->cancelled()) return false;
        assignError(errorMessage, QStringLiteral("资料包恢复已取消。"));
        return true;
    };
    if (cancelled()) return false;
    const QString packageRoot = QFileInfo(packagePath).canonicalFilePath();
    const QString library = QFileInfo(libraryRoot).canonicalFilePath();
    if (packageRoot.isEmpty() || library.isEmpty()
        || !QFileInfo(QDir(packageRoot).filePath(kPackageManifest)).isFile()) {
        assignError(errorMessage, QStringLiteral("所选目录不是有效的镜造资料包。"));
        return false;
    }
    if (errorMessage) errorMessage->clear();
    if (library.compare(packageRoot, Qt::CaseInsensitive) == 0
        || library.startsWith(packageRoot + QLatin1Char('/'), Qt::CaseInsensitive)
        || !QFileInfo(library).isDir() || !QFileInfo(library).isWritable()) {
        assignError(errorMessage, QStringLiteral("请选择资料包之外可写的恢复目录。"));
        return false;
    }
    if (!platform::validateLibraryPath(library, errorMessage)) return false;
    ProjectPackageManifest inspection;
    if (!readProjectPackageManifest(packageRoot, &inspection, errorMessage)) return false;
    if (!expectedManifestDigest.isEmpty()
        && (inspection.digest != expectedManifestDigest
            || packageRoot.compare(QDir::cleanPath(packagePath), Qt::CaseInsensitive) != 0
            || library.compare(QDir::cleanPath(libraryRoot), Qt::CaseInsensitive) != 0)) {
        assignError(errorMessage, QStringLiteral("资料包或恢复位置已变化，请重新预览并确认。"));
        return false;
    }
    const auto manifest = inspection.contents;
    const QString sourceId = manifest.value(QStringLiteral("sourceProjectId")).toString();
    const QString sourceName = manifest.value(QStringLiteral("sourceProjectName")).toString();
    const QJsonObject includes = manifest.value(QStringLiteral("includes")).toObject();
    QStringList omittedContents;
    const auto wasIncluded = [&includes](const QString& name) {
        return !includes.contains(name) || includes.value(name).toBool(true);
    };
    if (!wasIncluded(QStringLiteral("storyAndScript"))) {
        omittedContents.append(QStringLiteral("故事与剧本"));
    }
    if (!wasIncluded(QStringLiteral("creativeBible"))) {
        omittedContents.append(QStringLiteral("创作圣经（含角色/地点资料）"));
    }
    if (!wasIncluded(QStringLiteral("storyboard"))) {
        omittedContents.append(QStringLiteral("分镜"));
    }
    if (!wasIncluded(QStringLiteral("visualReferences"))) {
        omittedContents.append(QStringLiteral("视觉参考"));
    }
    if (!wasIncluded(QStringLiteral("versions"))
        || !wasIncluded(QStringLiteral("storyAndScript"))) {
        omittedContents.append(QStringLiteral("版本与历史记录"));
    }
    if (!wasIncluded(QStringLiteral("media"))) {
        omittedContents.append(QStringLiteral("媒体文件"));
    }
    const QJsonArray fileRecords = manifest.value(QStringLiteral("files")).toArray();
    QString phase = QStringLiteral("校验资料包文件");
    qint64 completedBytes = 0;
    const auto reportProgress = [&](int percent) {
        if (control && control->progress) control->progress(phase, percent);
    };
    const auto checkpoint = [&](qint64 bytes) {
        if (cancelled()) return false;
        completedBytes += bytes;
        const int percent = inspection.totalBytes <= 0 ? 0
            : static_cast<int>(std::clamp(100.0 * static_cast<double>(completedBytes)
                / static_cast<double>(inspection.totalBytes), 0.0, 100.0));
        reportProgress(percent);
        return !cancelled();
    };
    reportProgress(0);
    QJsonObject projectDatabaseRecord;
    QSet<QString> normalizedPaths;
    for (const QJsonValue& value : fileRecords) {
        if (!value.isObject()) {
            assignError(errorMessage, QStringLiteral("资料包文件清单包含无效项目。"));
            return false;
        }
        if (cancelled()) return false;
        QString relativePath;
        if (!validatePackageFile(packageRoot, value.toObject(), &relativePath, errorMessage, checkpoint)
            || normalizedPaths.contains(relativePath)) {
            if (errorMessage != nullptr && errorMessage->isEmpty()) {
                *errorMessage = QStringLiteral("资料包文件清单包含重复路径。");
            }
            return false;
        }
        normalizedPaths.insert(relativePath);
        if (relativePath == QStringLiteral("project.sqlite")) {
            projectDatabaseRecord = value.toObject();
        }
    }
    if (projectDatabaseRecord.isEmpty()) {
        assignError(errorMessage, QStringLiteral("资料包不包含作品数据库。"));
        return false;
    }

    const QString projectId = restoredId.isEmpty()
        ? QUuid::createUuid().toString(QUuid::WithoutBraces) : restoredId;
    if (QUuid::fromString(projectId).isNull()
        || QUuid::fromString(projectId).toString(QUuid::WithoutBraces) != projectId
        || QUuid::fromString(projectId) == QUuid::fromString(sourceId)) {
        assignError(errorMessage, QStringLiteral("恢复副本身份无效，请重新预览。"));
        return false;
    }
    const QString projectName = restoredName.trimmed().isEmpty()
        ? sourceName + QStringLiteral("（恢复副本）") : restoredName.trimmed();
    const QString targetPath = QDir(library).filePath(projectId);
    if (QFileInfo::exists(targetPath)) {
        assignError(errorMessage, QStringLiteral("恢复目标已被占用，请重新预览生成新的副本位置。"));
        return false;
    }
    if (cancelled()) return false;
    QTemporaryDir stage(QDir(library).filePath(QStringLiteral(".restore-XXXXXX")));
    if (!stage.isValid()) {
        assignError(errorMessage, QStringLiteral("无法创建恢复副本的临时目录。"));
        return false;
    }
    const QString stagePath = stage.path();
    const auto fail = [&](QString message) {
        if (cancelled()) message = QStringLiteral("资料包恢复已取消。");
        const bool cleaned = stage.remove();
        assignError(errorMessage, cleaned ? message
            : message + QStringLiteral(" 临时副本清理失败，请检查：") + stagePath);
        return false;
    };
    phase = QStringLiteral("复制资料包文件");
    completedBytes = 0;
    reportProgress(0);
    for (const QString& relativePath : normalizedPaths) {
        if (cancelled()) return fail(QStringLiteral("资料包恢复已取消。"));
        const QString sourceFile = QDir(packageRoot).filePath(relativePath);
        const QString destination = QDir(stagePath).filePath(relativePath);
        if (!QDir().mkpath(QFileInfo(destination).absolutePath()))
            return fail(QStringLiteral("无法创建恢复文件目录：") + relativePath);
        if (!copyPackageFile(sourceFile, destination, checkpoint, errorMessage))
            return fail(errorMessage ? *errorMessage : QStringLiteral("资料包文件复制失败。"));
    }
    phase = QStringLiteral("核验复制后的文件");
    completedBytes = 0;
    reportProgress(0);
    // 再核验实际复制结果，防止源文件在首次校验与复制之间发生变化。
    for (const auto& value : fileRecords) {
        QString relativePath;
        if (!checkpoint(0) || !validatePackageFile(stagePath, value.toObject(), &relativePath, errorMessage, checkpoint))
            return fail(errorMessage ? *errorMessage : QStringLiteral("复制结果校验失败。"));
    }
    if (cancelled()) return fail(QStringLiteral("资料包恢复已取消。"));
    phase = QStringLiteral("核对来源记录与作品数据");
    reportProgress(-1);
    ProjectPackageManifest latest;
    if (!readProjectPackageManifest(packageRoot, &latest, errorMessage)
        || latest.digest != inspection.digest) {
        return fail(QStringLiteral("恢复过程中资料包清单发生变化，请重新预览并确认。"));
    }
    // 从已校验的数据库与复制后的原件重建状态，不信任外部清单中的提示文字。
    QJsonArray restoredSources;
    if (!inspectPackageSources(stagePath, wasIncluded(QStringLiteral("media")),
                               &restoredSources, errorMessage, control ? control->cancelled : std::function<bool()>{}))
        return fail(errorMessage ? *errorMessage : QStringLiteral("来源记录校验失败。"));
    if (manifest.contains(QStringLiteral("sourceDocuments"))
        && (!manifest.value(QStringLiteral("sourceDocuments")).isArray()
            || manifest.value(QStringLiteral("sourceDocuments")).toArray() != restoredSources)) {
        return fail(QStringLiteral("资料包中的文档来源清单与实际内容不一致。"));
    }
    QString persistedNotice;
    QJsonArray restoredVisualSources;
    if (!inspectPackageVisualSources(stagePath, wasIncluded(QStringLiteral("media")), &restoredVisualSources,
        errorMessage, control ? control->cancelled : std::function<bool()>{})) return fail(*errorMessage);
    if (manifest.contains(QStringLiteral("visualSources"))
        && (!manifest.value(QStringLiteral("visualSources")).isArray() || manifest.value(QStringLiteral("visualSources")).toArray() != restoredVisualSources))
        return fail(QStringLiteral("资料包的图片来源清单与实际内容不一致。"));
    const QString restoredNoticePath = QDir(stagePath).filePath(kPackageNoticeFile);
    if (QFileInfo::exists(restoredNoticePath)) {
        QFile existingNotice(restoredNoticePath);
        if (!existingNotice.open(QIODevice::ReadOnly)
            || existingNotice.size() > 16000) {
            return fail(QStringLiteral("资料包中的范围提示无效或过长。"));
        }
        persistedNotice = QString::fromUtf8(existingNotice.readAll()).trimmed();
    }
    QString newOmissionNotice = omittedContents.isEmpty()
        ? QString()
        : QStringLiteral("未随包提供：") + omittedContents.join(QStringLiteral("、"))
              + QStringLiteral("。");
    int missingSources = 0;
    int missingImages = 0;
    for (const auto& source : restoredVisualSources) {
        if (source.toObject().value(QStringLiteral("fileStatus")) != QStringLiteral("included")) ++missingImages;
    }
    if (missingImages > 0)
        newOmissionNotice += QStringLiteral("参考图片缺失或未随包提供 %1 份；来源与授权记录已保留，可在参考图片窗口补回同一原件。")
                                 .arg(missingImages);
    for (const auto& source : restoredSources) {
        if (source.toObject().value(QStringLiteral("status")).toString() == QStringLiteral("missing")) ++missingSources;
    }
    if (missingSources > 0) {
        newOmissionNotice += QStringLiteral("导入原件缺失 %1 份；已保留文字和校正记录，请在导入记录中查看对应原件。")
                                 .arg(missingSources);
    }
    if (!newOmissionNotice.isEmpty()
        && !persistedNotice.contains(newOmissionNotice, Qt::CaseSensitive)) {
        if (!persistedNotice.isEmpty()) {
            persistedNotice += QLatin1Char('\n');
        }
        persistedNotice += newOmissionNotice;
    }
    if (persistedNotice.size() > 16000) {
        return fail(QStringLiteral("合并后的资料包范围提示过长。"));
    }
    if (!persistedNotice.isEmpty()) {
        QSaveFile noticeFile(restoredNoticePath);
        const QByteArray noticeBytes = persistedNotice.toUtf8();
        if (!noticeFile.open(QIODevice::WriteOnly)
            || noticeFile.write(noticeBytes) != noticeBytes.size()
            || !noticeFile.commit()) {
            return fail(QStringLiteral("无法保存恢复后的资料包范围提示。"));
        }
    }
    if (cancelled()) return fail(QStringLiteral("资料包恢复已取消。"));
    const QString restoredDatabasePath = QDir(stagePath).filePath(QStringLiteral("project.sqlite"));
    if (!rewriteRestoredIdentity(restoredDatabasePath, sourceId, projectId,
                                 projectName, errorMessage, resetArchive)) {
        return fail(errorMessage ? *errorMessage : QStringLiteral("恢复作品身份失败。"));
    }
    if (cancelled() || (control && control->beginPublish && !control->beginPublish()))
        return fail(QStringLiteral("资料包恢复已取消。"));
    phase = QStringLiteral("正在完成恢复，暂不可取消");
    reportProgress(-1);
    if (!QDir(library).rename(QFileInfo(stagePath).fileName(), projectId)) {
        return fail(QStringLiteral("无法将恢复副本移入作品资料库；资料包仍可重试。"));
    }

    stage.setAutoRemove(false);
    if (restoredProject != nullptr) {
        restoredProject->id = projectId;
        restoredProject->name = projectName;
        restoredProject->path = targetPath;
        restoredProject->projectType = manifest.value(QStringLiteral("sourceProjectType"))
                                          .toString(QStringLiteral("single_short"));
        restoredProject->contentStatus = QStringLiteral("draft");
        restoredProject->lastSavedAt = QDateTime::currentDateTimeUtc();
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    if (contentsNotice != nullptr) {
        *contentsNotice = persistedNotice.isEmpty()
            ? QStringLiteral("恢复范围：资料包中的可选内容均已纳入。")
            : QStringLiteral("资料包范围提示：") + persistedNotice;
    }
    return true;
}

} // 命名空间 sceneforge::project
