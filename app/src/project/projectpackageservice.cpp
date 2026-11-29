#include "projectpackageservice.h"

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
#include <QUuid>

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

bool hashFile(const QString& path, QString* digest, qint64* size, QString* errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        assignError(errorMessage, QStringLiteral("无法读取资料包文件：") + path);
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 totalSize = 0;
    while (!file.atEnd()) {
        const QByteArray data = file.read(1024 * 1024);
        if (data.isEmpty() && file.error() != QFileDevice::NoError) {
            assignError(errorMessage, QStringLiteral("读取资料包文件失败：") + path);
            return false;
        }
        hash.addData(data);
        totalSize += data.size();
    }
    *digest = QString::fromLatin1(hash.result().toHex());
    *size = totalSize;
    return true;
}

bool appendFileRecord(const QString& path,
                      const QString& relativePath,
                      QJsonArray* files,
                      QString* errorMessage)
{
    QString digest;
    qint64 size = 0;
    if (!hashFile(path, &digest, &size, errorMessage)) {
        return false;
    }
    files->append(QJsonObject{
        {QStringLiteral("path"), relativePath},
        {QStringLiteral("sha256"), digest},
        {QStringLiteral("size"), size}
    });
    return true;
}

bool copyMediaDirectory(const QString& sourceRoot,
                        const QString& packageRoot,
                        QJsonArray* files,
                        QString* errorMessage)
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
        QDirIterator iterator(sourceDirectory, QDir::Files | QDir::NoDotAndDotDot,
                              QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const QString sourcePath = iterator.next();
            const QFileInfo sourceInfo(sourcePath);
            if (sourceInfo.isSymLink() || !sourceInfo.isFile()) {
                assignError(errorMessage,
                            QStringLiteral("资料包不支持包含符号链接或特殊文件：")
                                + sourcePath);
                return false;
            }
            const QString relativePath = QDir(sourceRoot).relativeFilePath(sourcePath)
                                             .replace(QLatin1Char('\\'), QLatin1Char('/'));
            const QString targetPath = QDir(packageRoot).filePath(relativePath);
            if (!QDir().mkpath(QFileInfo(targetPath).absolutePath())
                || !QFile::copy(sourcePath, targetPath)) {
                assignError(errorMessage,
                            QStringLiteral("无法复制媒体文件到资料包：") + relativePath);
                return false;
            }
            if (!appendFileRecord(targetPath, relativePath, files, errorMessage)) {
                return false;
            }
        }
    }
    return true;
}

bool copyPersistentFiles(const QString& sourceRoot, const QString& packageRoot,
                         QJsonArray* files, QString* errorMessage)
{
    QDirIterator iterator(sourceRoot,
                          QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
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
            || !QFile::copy(info.absoluteFilePath(), destination)
            || !appendFileRecord(destination, relative, files, errorMessage)) {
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
                        "DELETE FROM content_history WHERE scope_type NOT IN "
                        "('scene', 'script_block')"))) {
                    failure = QStringLiteral("无法清除未纳入创作圣经的历史快照：")
                              + sqlError;
                }
                const bool includesAllContent = contents.storyAndScript
                    && contents.creativeBible && contents.storyboard
                    && contents.visualReferences && includeVersions;
                if (failure.isEmpty() && !includesAllContent
                    && (!execute(QStringLiteral("DELETE FROM ai_generation_tasks"))
                        || !execute(QStringLiteral("DELETE FROM story_impact_findings"))
                        || !execute(QStringLiteral("DELETE FROM quality_finding_reviews")))) {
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
                    success = true;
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

bool isSafeRelativePath(const QString& value, QString* normalizedPath)
{
    QString path = value;
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QString cleaned = QDir::cleanPath(path);
    if (path.trimmed().isEmpty() || QFileInfo(path).isAbsolute()
        || cleaned == QStringLiteral(".") || cleaned == QStringLiteral("..")
        || cleaned.startsWith(QStringLiteral("../")) || cleaned.startsWith(QLatin1Char('/'))
        || cleaned.contains(QLatin1Char(':'))) {
        return false;
    }
    *normalizedPath = cleaned;
    return true;
}

bool validatePackageFile(const QString& packageRoot,
                         const QJsonObject& record,
                         QString* normalizedPath,
                         QString* errorMessage)
{
    if (!record.value(QStringLiteral("path")).isString()
        || !isSafeRelativePath(record.value(QStringLiteral("path")).toString(),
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
        || !hashFile(canonicalFile, &digest, &size, errorMessage)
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
                             QString* errorMessage)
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
            updateInfo.prepare(QStringLiteral(
                "UPDATE project_info SET project_id=?, name=?, updated_at=? WHERE singleton=1"));
            updateInfo.addBindValue(projectId);
            updateInfo.addBindValue(projectName);
            updateInfo.addBindValue(updatedAt);
            QSqlQuery updateHistory(database);
            updateHistory.prepare(QStringLiteral(
                "UPDATE content_history SET scope_id=? "
                "WHERE scope_type='project' AND scope_id=?"));
            updateHistory.addBindValue(projectId);
            updateHistory.addBindValue(sourceProjectId);
            if (updateInfo.exec() && updateInfo.numRowsAffected() == 1
                && updateHistory.exec()) {
                updateInfo.finish();
                updateHistory.finish();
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

void removePartialDirectory(const QString& path)
{
    if (QFileInfo::exists(path)) {
        QDir(path).removeRecursively();
    }
}

} // namespace

static bool createPackageInternal(const ProjectInfo& project,
                                  const QString& packagePath,
                                  const ProjectPackageContents& contents,
                                  QString* errorMessage,
                                  bool includePersistentFiles)
{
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
    if (canonicalParent.isEmpty() || canonicalParent == sourceRoot
        || canonicalParent.startsWith(sourceRoot + QDir::separator(), Qt::CaseInsensitive)) {
        assignError(errorMessage, QStringLiteral("资料包必须保存在作品目录之外。"));
        return false;
    }
    const QString stagePath = targetPath + QStringLiteral(".partial-")
                              + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkpath(stagePath)) {
        assignError(errorMessage, QStringLiteral("无法创建资料包临时目录。"));
        return false;
    }
    const auto fail = [&](const QString& message) {
        removePartialDirectory(stagePath);
        assignError(errorMessage, message);
        return false;
    };

    QJsonArray files;
    const QString databasePath = QDir(stagePath).filePath(QStringLiteral("project.sqlite"));
    if (!snapshotDatabase(QDir(sourceRoot).filePath(QStringLiteral("project.sqlite")),
                          databasePath, errorMessage)) {
        removePartialDirectory(stagePath);
        return false;
    }
    if (!includePersistentFiles
        && !applyPackageContents(databasePath, contents, errorMessage)) {
        removePartialDirectory(stagePath);
        return false;
    }
    if (!appendFileRecord(databasePath, QStringLiteral("project.sqlite"), &files, errorMessage)
        || (includePersistentFiles
                && !copyPersistentFiles(sourceRoot, stagePath, &files, errorMessage))
        || (!includePersistentFiles && contents.media
            && !copyMediaDirectory(sourceRoot, stagePath, &files, errorMessage))) {
        removePartialDirectory(stagePath);
        return false;
    }
    const QString existingNoticePath = QDir(sourceRoot).filePath(kPackageNoticeFile);
    if (QFileInfo::exists(existingNoticePath)) {
        const QString packageNoticePath = QDir(stagePath).filePath(kPackageNoticeFile);
        if (!QFileInfo(existingNoticePath).isFile() || QFileInfo(existingNoticePath).isSymLink()
            || !QFile::copy(existingNoticePath, packageNoticePath)
            || !appendFileRecord(packageNoticePath, kPackageNoticeFile, &files, errorMessage)) {
            removePartialDirectory(stagePath);
            assignError(errorMessage, QStringLiteral("无法保留作品中的资料包范围提示。"));
            return false;
        }
    }

    const bool includeVersions = contents.versions && contents.storyAndScript;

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
        {QStringLiteral("files"), files}
    };
    QSaveFile manifestFile(QDir(stagePath).filePath(kPackageManifest));
    const QByteArray manifestBytes = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    if (!manifestFile.open(QIODevice::WriteOnly)
        || manifestFile.write(manifestBytes) != manifestBytes.size()
        || !manifestFile.commit()) {
        return fail(QStringLiteral("无法写入资料包清单，临时结果已清理。"));
    }
    if (!QDir(parentDirectory).exists()) {
        return fail(QStringLiteral("资料包目标父目录不存在。"));
    }
    if (!QDir(parentDirectory).rename(QFileInfo(stagePath).fileName(),
                                      QFileInfo(targetPath).fileName())) {
        return fail(QStringLiteral("无法发布资料包；原作品保持不变。"));
    }
    if (errorMessage != nullptr) {
        errorMessage->clear();
    }
    return true;
}

bool ProjectPackageService::createPackage(const ProjectInfo& project,
                                          const QString& packagePath,
                                          bool includeMedia,
                                          QString* errorMessage,
                                          bool includePersistentFiles)
{
    ProjectPackageContents contents;
    contents.media = includeMedia;
    return createPackageInternal(project, packagePath, contents,
                                 errorMessage, includePersistentFiles);
}

bool ProjectPackageService::createPackage(const ProjectInfo& project,
                                          const QString& packagePath,
                                          const ProjectPackageContents& contents,
                                          QString* errorMessage)
{
    return createPackageInternal(project, packagePath, contents, errorMessage, false);
}

bool ProjectPackageService::restorePackage(const QString& packagePath,
                                           const QString& libraryRoot,
                                           ProjectInfo* restoredProject,
                                           QString* errorMessage,
                                           const QString& restoredName,
                                           QString* contentsNotice)
{
    const QString packageRoot = QFileInfo(packagePath).canonicalFilePath();
    const QString library = QFileInfo(libraryRoot).canonicalFilePath();
    if (packageRoot.isEmpty() || library.isEmpty()
        || !QFileInfo(QDir(packageRoot).filePath(kPackageManifest)).isFile()) {
        assignError(errorMessage, QStringLiteral("所选目录不是有效的镜造资料包。"));
        return false;
    }
    QFile manifestFile(QDir(packageRoot).filePath(kPackageManifest));
    if (!manifestFile.open(QIODevice::ReadOnly)) {
        assignError(errorMessage, QStringLiteral("无法读取资料包清单。"));
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(manifestFile.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        assignError(errorMessage, QStringLiteral("资料包清单格式无效。"));
        return false;
    }
    const QJsonObject manifest = document.object();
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
    if (manifest.value(QStringLiteral("format")).toString()
            != QStringLiteral("sceneforge-project-package")
        || manifest.value(QStringLiteral("version")).toInt() < 1
        || manifest.value(QStringLiteral("version")).toInt() > kPackageVersion
        || QUuid::fromString(sourceId).isNull() || sourceName.trimmed().isEmpty()
        || fileRecords.isEmpty() || fileRecords.size() > 100000) {
        assignError(errorMessage, QStringLiteral("资料包版本、身份或文件清单无效。"));
        return false;
    }

    QJsonObject projectDatabaseRecord;
    QSet<QString> normalizedPaths;
    for (const QJsonValue& value : fileRecords) {
        if (!value.isObject()) {
            assignError(errorMessage, QStringLiteral("资料包文件清单包含无效项目。"));
            return false;
        }
        QString relativePath;
        if (!validatePackageFile(packageRoot, value.toObject(), &relativePath, errorMessage)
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

    const QString projectId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString projectName = restoredName.trimmed().isEmpty()
        ? sourceName + QStringLiteral("（恢复副本）") : restoredName.trimmed();
    const QString targetPath = QDir(library).filePath(projectId);
    const QString stagePath = QDir(library).filePath(
        QStringLiteral(".restore-") + QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (QFileInfo::exists(targetPath) || !QDir().mkpath(stagePath)) {
        assignError(errorMessage, QStringLiteral("无法创建恢复副本的临时目录。"));
        return false;
    }
    const auto fail = [&](const QString& message) {
        removePartialDirectory(stagePath);
        assignError(errorMessage, message);
        return false;
    };
    for (const QString& relativePath : normalizedPaths) {
        const QString sourceFile = QDir(packageRoot).filePath(relativePath);
        const QString destination = QDir(stagePath).filePath(relativePath);
        if (!QDir().mkpath(QFileInfo(destination).absolutePath())
            || !QFile::copy(sourceFile, destination)) {
            return fail(QStringLiteral("无法复制资料包文件：") + relativePath);
        }
    }
    QString persistedNotice;
    const QString restoredNoticePath = QDir(stagePath).filePath(kPackageNoticeFile);
    if (QFileInfo::exists(restoredNoticePath)) {
        QFile existingNotice(restoredNoticePath);
        if (!existingNotice.open(QIODevice::ReadOnly)
            || existingNotice.size() > 16000) {
            return fail(QStringLiteral("资料包中的范围提示无效或过长。"));
        }
        persistedNotice = QString::fromUtf8(existingNotice.readAll()).trimmed();
    }
    const QString newOmissionNotice = omittedContents.isEmpty()
        ? QString()
        : QStringLiteral("未随包提供：") + omittedContents.join(QStringLiteral("、"))
              + QStringLiteral("。");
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
    const QString restoredDatabasePath = QDir(stagePath).filePath(QStringLiteral("project.sqlite"));
    if (!rewriteRestoredIdentity(restoredDatabasePath, sourceId, projectId,
                                 projectName, errorMessage)) {
        removePartialDirectory(stagePath);
        return false;
    }
    if (!QDir(library).rename(QFileInfo(stagePath).fileName(), projectId)) {
        return fail(QStringLiteral("无法将恢复副本移入作品资料库；资料包仍可重试。"));
    }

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
