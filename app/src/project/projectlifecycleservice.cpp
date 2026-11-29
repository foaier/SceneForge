#include "projectlifecycleservice.h"

#include "projectpackageservice.h"
#include "projectrepository.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>

#include <algorithm>

namespace sceneforge::project {
namespace {

void assignError(QString* destination, const QString& message)
{
    if (destination != nullptr) {
        *destination = message;
    }
}

bool openClosedProject(ProjectRepository* repository, const QString& libraryRoot,
                       const QString& projectPath, ProjectInfo* info, QString* errorMessage)
{
    if (QFileInfo(projectPath).isSymLink()) {
        assignError(errorMessage, QStringLiteral("作品管理不支持符号链接目录。"));
        return false;
    }
    return repository->setLibraryRoot(libraryRoot, errorMessage)
           && repository->openProject(projectPath, info, errorMessage);
}

bool addDatabaseContent(QCryptographicHash* fingerprint, const QString& databasePath,
                        QString* errorMessage)
{
    const QString connectionName = QStringLiteral("lifecycle-digest-")
                                   + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool success = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        database.setDatabaseName(databasePath);
        database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=1500"));
        if (!database.open()) {
            assignError(errorMessage, QStringLiteral("无法读取作品数据库以确认移除范围：")
                                         + database.lastError().text());
        } else {
            QSqlQuery tables(database);
            if (!tables.exec(QStringLiteral(
                    "SELECT name FROM sqlite_master WHERE type='table' "
                    "AND name NOT LIKE 'sqlite_%' ORDER BY name"))) {
                assignError(errorMessage, QStringLiteral("无法检查作品数据库内容。"));
            } else {
                QStringList tableNames;
                while (tables.next()) {
                    tableNames.append(tables.value(0).toString());
                }
                tables.finish();
                success = true;
                for (const QString& tableName : tableNames) {
                    QString quotedName = tableName;
                    quotedName.replace(QLatin1Char('"'), QStringLiteral("\"\""));
                    QSqlQuery rows(database);
                    if (!rows.exec(QStringLiteral("SELECT * FROM \"") + quotedName
                                   + QStringLiteral("\""))) {
                        assignError(errorMessage, QStringLiteral("无法校验作品数据表：") + tableName);
                        success = false;
                        break;
                    }
                    fingerprint->addData(tableName.toUtf8());
                    fingerprint->addData(QByteArray(1, '\0'));
                    QList<QByteArray> serializedRows;
                    while (rows.next()) {
                        QByteArray row;
                        for (int column = 0; column < rows.record().count(); ++column) {
                            const QVariant value = rows.value(column);
                            row += value.isNull() ? QByteArray(1, '\1') : QByteArray(1, '\2');
                            row += value.toString().toUtf8();
                            row += '\0';
                        }
                        serializedRows.append(row);
                    }
                    rows.finish();
                    std::sort(serializedRows.begin(), serializedRows.end());
                    for (const QByteArray& row : serializedRows) {
                        fingerprint->addData(row);
                        fingerprint->addData(QByteArray(1, '\n'));
                    }
                }
            }
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
    return success;
}

QVariantMap inspectProject(const ProjectInfo& project, QString* errorMessage)
{
    QStringList entries;
    QDirIterator iterator(project.path,
                          QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        iterator.next();
        const QFileInfo info = iterator.fileInfo();
        const QString relativePath = QDir(project.path).relativeFilePath(info.absoluteFilePath());
        if (relativePath == QStringLiteral(".sceneforge.lock")) {
            continue;
        }
        if (relativePath == QStringLiteral("project.sqlite-wal")
            || relativePath == QStringLiteral("project.sqlite-shm")
            || relativePath == QStringLiteral("project.sqlite-journal")) {
            continue;
        }
        const QString canonicalRelative = QDir(project.path).relativeFilePath(info.canonicalFilePath());
        if (info.isSymLink() || (!info.isFile() && !info.isDir())
            || canonicalRelative.startsWith(QStringLiteral("../"))
            || QFileInfo(canonicalRelative).isAbsolute()) {
            assignError(errorMessage, QStringLiteral("作品包含链接或特殊文件，请先整理后重试：") + relativePath);
            return {};
        }
        entries.append(relativePath);
    }
    std::sort(entries.begin(), entries.end());
    QStringList files;
    qint64 totalBytes = 0;
    int mediaCount = 0;
    QCryptographicHash fingerprint(QCryptographicHash::Sha256);
    fingerprint.addData(project.id.toUtf8());
    for (const QString& path : entries) {
        const QFileInfo info(QDir(project.path).filePath(path));
        fingerprint.addData(path.toUtf8());
        fingerprint.addData(QByteArray(1, '\0'));
        fingerprint.addData(QByteArray::number(info.size()));
        fingerprint.addData(QByteArray(1, '\0'));
        fingerprint.addData(QByteArray::number(info.lastModified().toMSecsSinceEpoch()));
        fingerprint.addData(QByteArray(1, '\0'));
        if (!info.isFile()) {
            continue;
        }
        files.append(path);
        totalBytes += info.size();
        if (path.startsWith(QStringLiteral("media/"))) {
            ++mediaCount;
        }
        if (path == QStringLiteral("project.sqlite")
            || path.startsWith(QStringLiteral("project.sqlite-"))) {
            continue;
        }
        // 大型媒体和导出文件使用路径/大小/修改时间校验，避免预览删除时同步读取整段视频。
        if (info.size() <= 1024 * 1024) {
            QFile content(info.absoluteFilePath());
            if (!content.open(QIODevice::ReadOnly) || !fingerprint.addData(&content)) {
                assignError(errorMessage, QStringLiteral("无法校验待移除作品文件：") + path);
                return {};
            }
        }
    }
    if (!addDatabaseContent(&fingerprint,
                            QDir(project.path).filePath(QStringLiteral("project.sqlite")),
                            errorMessage)) {
        return {};
    }
    return {{QStringLiteral("id"), project.id}, {QStringLiteral("name"), project.name},
            {QStringLiteral("path"), project.path}, {QStringLiteral("files"), files},
            {QStringLiteral("fileCount"), files.size()}, {QStringLiteral("mediaCount"), mediaCount},
            {QStringLiteral("totalBytes"), totalBytes},
            {QStringLiteral("token"), QString::fromLatin1(fingerprint.result().toHex())}};
}

bool matchesPreview(const ProjectInfo& project, const QVariantMap& preview, QString* errorMessage)
{
    const QVariantMap current = inspectProject(project, errorMessage);
    if (current.isEmpty()) {
        return false;
    }
    if (preview.value(QStringLiteral("id")) != current.value(QStringLiteral("id"))
        || preview.value(QStringLiteral("token")).toString().isEmpty()
        || preview.value(QStringLiteral("token")) != current.value(QStringLiteral("token"))) {
        assignError(errorMessage, QStringLiteral("作品内容或文件范围已变化，请重新查看移除范围后再确认。"));
        return false;
    }
    return true;
}

} // 命名空间

bool ProjectLifecycleService::duplicateProject(const QString& libraryRoot,
                                               const QString& projectPath,
                                               ProjectInfo* copy, QString* errorMessage)
{
    ProjectRepository source;
    ProjectInfo project;
    if (!openClosedProject(&source, libraryRoot, projectPath, &project, errorMessage)) {
        return false;
    }
    const QVariantMap inspected = inspectProject(project, errorMessage);
    if (inspected.isEmpty()) {
        return false;
    }
    QTemporaryDir temporary;
    if (!temporary.isValid()) {
        assignError(errorMessage, QStringLiteral("无法创建复制作品所需的临时目录。"));
        return false;
    }
    const QString packagePath = QDir(temporary.path()).filePath(QStringLiteral("copy.sfpackage"));
    ProjectInfo restored;
    if (!ProjectPackageService::createPackage(project, packagePath, true, errorMessage, true)
        || !ProjectPackageService::restorePackage(packagePath, libraryRoot, &restored,
                                                  errorMessage, project.name + QStringLiteral("（副本）"))) {
        return false;
    }
    ProjectRepository destination;
    ProjectInfo destinationInfo;
    if (!openClosedProject(&destination, libraryRoot, restored.path, &destinationInfo, errorMessage)
        || !destination.setArchived(false, errorMessage)) {
        destination.closeProject();
        QDir(restored.path).removeRecursively();
        return false;
    }
    if (copy != nullptr) {
        *copy = destination.currentProject();
    }
    return true;
}

bool ProjectLifecycleService::setArchived(const QString& libraryRoot, const QString& projectPath,
                                          bool archived, QString* errorMessage)
{
    ProjectRepository repository;
    ProjectInfo project;
    return openClosedProject(&repository, libraryRoot, projectPath, &project, errorMessage)
           && repository.setArchived(archived, errorMessage);
}

QVariantMap ProjectLifecycleService::removalPreview(const QString& libraryRoot,
                                                    const QString& projectPath,
                                                    QString* errorMessage)
{
    ProjectRepository repository;
    ProjectInfo project;
    if (!openClosedProject(&repository, libraryRoot, projectPath, &project, errorMessage)) {
        return {};
    }
    return inspectProject(project, errorMessage);
}

bool ProjectLifecycleService::backupBeforeRemoval(const QString& libraryRoot,
                                                  const QVariantMap& preview,
                                                  const QString& parentDirectory,
                                                  QString* packagePath, QString* errorMessage)
{
    ProjectRepository repository;
    ProjectInfo project;
    if (!openClosedProject(&repository, libraryRoot, preview.value(QStringLiteral("path")).toString(),
                           &project, errorMessage)) {
        if (errorMessage != nullptr && errorMessage->isEmpty()) {
            assignError(errorMessage, QStringLiteral("无法重新打开作品以创建移除前资料包。"));
        }
        return false;
    }
    if (!matchesPreview(project, preview, errorMessage)) {
        if (errorMessage != nullptr && errorMessage->isEmpty()) {
            assignError(errorMessage, QStringLiteral("作品移除范围校验失败，请重新预览。"));
        }
        return false;
    }
    const QString target = QDir(parentDirectory).filePath(
        QStringLiteral("SceneForge-before-removal-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".sfpackage"));
    if (!ProjectPackageService::createPackage(project, target, true, errorMessage, true)) {
        if (errorMessage != nullptr && errorMessage->isEmpty()) {
            assignError(errorMessage, QStringLiteral("无法创建移除前资料包；原作品保持不变。"));
        }
        return false;
    }
    if (packagePath != nullptr) {
        *packagePath = target;
    }
    return true;
}

bool ProjectLifecycleService::removeProject(const QString& libraryRoot, const QVariantMap& preview,
                                           QString* errorMessage)
{
    ProjectRepository repository;
    ProjectInfo project;
    return openClosedProject(&repository, libraryRoot, preview.value(QStringLiteral("path")).toString(),
                              &project, errorMessage)
           && matchesPreview(project, preview, errorMessage)
           && repository.moveToTrash(errorMessage);
}

} // 命名空间 sceneforge::project
