#include "projectlifecycleservice.h"

#include "projectpackageservice.h"
#include "projectpackagecontrol.h"
#include "projectrepository.h"
#include "../ai/aiserviceprofile.h"
#include <QJsonDocument>
#include <QJsonObject>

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

bool operationCancelled(const std::function<bool()>& cancelled, QString* errorMessage)
{
    if (!cancelled || !cancelled()) return false;
    assignError(errorMessage, QStringLiteral("资料包创建已取消。"));
    return true;
}

bool addDatabaseContent(QCryptographicHash* fingerprint, const QString& databasePath,
                        QString* errorMessage, const std::function<bool()>& cancelled,
                        const std::function<void(const QString&, int)>& progress)
{
    const QString connectionName = QStringLiteral("lifecycle-digest-")
                                   + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool success = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", connectionName);
        database.setDatabaseName(databasePath);
        database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1500"));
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
                    if (progress) progress(QStringLiteral("核验移除数据库"), -1);
                    if (operationCancelled(cancelled, errorMessage)) { success = false; break; }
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
                        if (operationCancelled(cancelled, errorMessage)) { success = false; break; }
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
                    if (!success) break;
                    std::sort(serializedRows.begin(), serializedRows.end());
                    for (const QByteArray& row : serializedRows) {
                        if (operationCancelled(cancelled, errorMessage)) { success = false; break; }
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

QVariantMap inspectProject(const ProjectInfo& project, QString* errorMessage,
                           const std::function<bool()>& cancelled = {},
                           const std::function<void(const QString&, int)>& progress = {})
{
    if (progress) progress(QStringLiteral("扫描移除范围"), -1);
    if (operationCancelled(cancelled, errorMessage)) return {};
    QStringList entries;
    QDirIterator iterator(project.path,
                          QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        if (operationCancelled(cancelled, errorMessage)) return {};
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
    qsizetype inspected = 0;
    for (const QString& path : entries) {
        if (progress) progress(QStringLiteral("核验移除文件"), static_cast<int>(100 * inspected++ / entries.size()));
        if (operationCancelled(cancelled, errorMessage)) return {};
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
        // 大型媒体和导出文件使用路径/大小/修改时间校验，避免范围检查读取整段视频。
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
                            errorMessage, cancelled, progress)) {
        return {};
    }
    if (progress) progress(QStringLiteral("移除范围检查完成"), 100);
    if (operationCancelled(cancelled, errorMessage)) return {};
    return {{QStringLiteral("id"), project.id}, {QStringLiteral("name"), project.name},
            {QStringLiteral("path"), project.path}, {QStringLiteral("files"), files},
            {QStringLiteral("fileCount"), files.size()}, {QStringLiteral("mediaCount"), mediaCount},
            {QStringLiteral("totalBytes"), totalBytes},
            {QStringLiteral("token"), QString::fromLatin1(fingerprint.result().toHex())}};
}

bool matchesPreview(const ProjectInfo& project, const QVariantMap& preview, QString* errorMessage,
                     const std::function<bool()>& cancelled = {},
                     const std::function<void(const QString&, int)>& progress = {})
{
    const QVariantMap current = inspectProject(project, errorMessage, cancelled, progress);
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
                                               ProjectInfo* copy, QString* errorMessage,
                                               const ProjectPackageControl* control,
                                               QString* cleanupWarning)
{
    QString ignoredError;
    if (!errorMessage) errorMessage = &ignoredError;
    errorMessage->clear();
    if (copy) *copy = {};
    if (cleanupWarning) cleanupWarning->clear();
    const auto cancelled = control ? control->cancelled : std::function<bool()>{};
    const auto report = [&](const QString& phase, int percent) {
        if (control && control->progress) control->progress(phase, percent);
    };
    const auto normalizeError = [&] {
        if (*errorMessage == QStringLiteral("资料包创建已取消。")
            || *errorMessage == QStringLiteral("资料包恢复已取消。"))
            *errorMessage = QStringLiteral("作品复制已取消。");
        if (*errorMessage == QStringLiteral("作品内容或文件范围已变化，请重新查看移除范围后再确认。"))
            *errorMessage = QStringLiteral("作品内容或文件范围已变化，请重新发起复制。");
    };
    report(QStringLiteral("打开待复制作品"), -1);
    if (operationCancelled(cancelled, errorMessage)) { normalizeError(); return false; }
    ProjectRepository source;
    ProjectInfo project;
    if (!openClosedProject(&source, libraryRoot, projectPath, &project, errorMessage)) {
        return false;
    }
    const auto rangeProgress = [&](QString phase, int percent) {
        report(phase.replace(QStringLiteral("移除"), QStringLiteral("复制")), percent);
    };
    const QVariantMap inspected = inspectProject(project, errorMessage, cancelled, rangeProgress);
    if (inspected.isEmpty()) {
        normalizeError();
        return false;
    }
    QTemporaryDir temporary;
    if (!temporary.isValid()) {
        assignError(errorMessage, QStringLiteral("无法创建复制作品所需的临时目录。"));
        return false;
    }
    const QString packagePath = QDir(temporary.path()).filePath(QStringLiteral("copy.sfpackage"));
    const auto finish = [&](bool succeeded) {
        normalizeError();
        if (!temporary.remove()) {
            const auto warning = QStringLiteral("复制临时资料清理失败，请检查：") + temporary.path();
            if (succeeded) {
                if (cleanupWarning) *cleanupWarning = warning;
                else *errorMessage = warning;
            } else *errorMessage += QStringLiteral(" ") + warning;
        }
        return succeeded;
    };
    ProjectPackageControl packaging;
    packaging.cancelled = cancelled;
    packaging.progress = [&](const QString& phase, int percent) {
        report(phase == QStringLiteral("正在完成打包，暂不可取消")
            ? QStringLiteral("准备副本 · 完成临时资料") : QStringLiteral("准备副本 · ") + phase, percent);
    };
    // 中间资料包仅供本次复制使用；它的重命名不是最终发布，不能关闭取消入口。
    packaging.beginPublish = [&] { return !cancelled || !cancelled(); };
    if (!ProjectPackageService::createPackage(project, packagePath, true, errorMessage, true,
            &packaging, [&](QString* error) {
                report(QStringLiteral("复核复制范围"), -1);
                return matchesPreview(project, inspected, error, cancelled);
            })) return finish(false);

    ProjectPackageControl restoring;
    restoring.cancelled = cancelled;
    restoring.beginPublish = control ? control->beginPublish : std::function<bool()>{};
    restoring.progress = [&](const QString& phase, int percent) {
        report(phase == QStringLiteral("正在完成恢复，暂不可取消")
            ? QStringLiteral("正在完成复制，暂不可取消") : QStringLiteral("生成副本 · ") + phase, percent);
    };
    ProjectInfo restored;
    // 独立身份和取消归档均在临时副本内完成，正式发布后不再回滚可见作品。
    if (!ProjectPackageService::restorePackage(packagePath, libraryRoot, &restored,
            errorMessage, project.name + QStringLiteral("（副本）"), nullptr, {}, {}, &restoring, true))
        return finish(false);
    if (copy) *copy = restored;
    return finish(true);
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
                                                    QString* errorMessage,
                                                    const ProjectPackageControl* control)
{
    if (errorMessage) errorMessage->clear();
    const auto cancelled = control ? control->cancelled : std::function<bool()>{};
    const auto progress = control ? control->progress : std::function<void(const QString&, int)>{};
    if (progress) progress(QStringLiteral("打开待检查作品"), -1);
    if (operationCancelled(cancelled, errorMessage)) return {};
    ProjectRepository repository;
    ProjectInfo project;
    if (!openClosedProject(&repository, libraryRoot, projectPath, &project, errorMessage)) {
        return {};
    }
    auto preview = inspectProject(project, errorMessage, cancelled, progress);
    if (preview.isEmpty()) return {};
    ProjectDraft draft;
    if (!repository.loadDraft(&draft, errorMessage)) return {};
    QVariantList sends;
    for (const auto& task : draft.aiGenerationTasks) {
        ai::AiServiceProfile service; service.endpoint = task.endpoint;
        if (service.usesLoopbackEndpoint()) continue;
        const auto manifest = QJsonDocument::fromJson(task.contextManifestJson.toUtf8()).object();
        const auto disclosure = manifest.value("serviceDisclosure").toObject();
        sends.append(QVariantMap{{"id", task.id}, {"service", task.serviceName}, {"purpose", task.operation},
            {"target", task.targetTitle}, {"time", manifest.value("sendAttemptedAt").toString(task.createdAt)},
            {"deletionChannel", disclosure.value("deletionChannel").toString(QStringLiteral("未知"))},
            {"deletionLimits", disclosure.value("deletionLimits").toString(QStringLiteral("未知"))}});
    }
    preview.insert("externalSendRecords", sends);
    preview.insert("externalSendRecordCount", sends.size());
    preview.insert("privacyNotice", QStringLiteral("将一并移除作品内全部本地发送记录、请求正文、范围快照、候选及来源/授权历史。已有备份和其他资料包不变。移到回收站不保证安全擦除；不会自动删除第三方已接收的数据，也不会替您向服务方提交删除申请。"));
    return preview;
}

bool ProjectLifecycleService::backupBeforeRemoval(const QString& libraryRoot,
                                                  const QVariantMap& preview,
                                                  const QString& parentDirectory,
                                                  QString* packagePath, QString* errorMessage,
                                                  const ProjectPackageControl* control)
{
    QString ignoredError;
    if (!errorMessage) errorMessage = &ignoredError;
    errorMessage->clear();
    if (packagePath) packagePath->clear();
    const auto cancelled = control ? control->cancelled : std::function<bool()>{};
    const auto checkRange = [&](const ProjectInfo& project, const QString& phase, QString* error) {
        if (control && control->progress) control->progress(phase, -1);
        return !operationCancelled(cancelled, error) && matchesPreview(project, preview, error, cancelled);
    };
    if (operationCancelled(cancelled, errorMessage)) return false;
    ProjectRepository repository;
    ProjectInfo project;
    if (!openClosedProject(&repository, libraryRoot, preview.value(QStringLiteral("path")).toString(),
                           &project, errorMessage)) {
        if (errorMessage != nullptr && errorMessage->isEmpty()) {
            assignError(errorMessage, QStringLiteral("无法重新打开作品以创建移除前资料包。"));
        }
        return false;
    }
    if (!checkRange(project, QStringLiteral("核对移除范围"), errorMessage)) {
        if (errorMessage != nullptr && errorMessage->isEmpty()) {
            assignError(errorMessage, QStringLiteral("作品移除范围校验失败，请重新预览。"));
        }
        return false;
    }
    const QString target = QDir(parentDirectory).filePath(
        QStringLiteral("SceneForge-before-removal-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".sfpackage"));
    if (!ProjectPackageService::createPackage(project, target, true, errorMessage, true, control,
            [&](QString* error) { return checkRange(project, QStringLiteral("复核移除范围"), error); })) {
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
                                           QString* errorMessage, const ProjectPackageControl* control,
                                           const platform::TrashOperation& operation)
{
    QString ignoredError;
    if (!errorMessage) errorMessage = &ignoredError;
    errorMessage->clear();
    const auto cancelled = control ? control->cancelled : std::function<bool()>{};
    const auto progress = control ? control->progress : std::function<void(const QString&, int)>{};
    const auto checkCancelled = [&] {
        if (!cancelled || !cancelled()) return false;
        *errorMessage = QStringLiteral("作品移除已取消。");
        return true;
    };
    if (progress) progress(QStringLiteral("复核待移除作品"), -1);
    if (checkCancelled()) return false;
    ProjectRepository repository;
    ProjectInfo project;
    if (!openClosedProject(&repository, libraryRoot, preview.value(QStringLiteral("path")).toString(),
                              &project, errorMessage)) return false;
    if (!matchesPreview(project, preview, errorMessage, cancelled, progress)) {
        checkCancelled();
        return false;
    }
    if (progress) progress(QStringLiteral("准备移到系统回收站"), -1);
    if (checkCancelled()) return false;
    if (control && control->beginPublish && !control->beginPublish()) {
        *errorMessage = QStringLiteral("作品移除已取消。");
        return false;
    }
    if (progress) progress(QStringLiteral("正在移到系统回收站"), -1);
    return repository.moveToTrash(errorMessage, operation);
}

} // 命名空间 sceneforge::project
