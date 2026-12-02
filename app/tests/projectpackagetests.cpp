#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/documents/documentimportcontroller.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>

#include <iostream>
#include <stdexcept>

using sceneforge::project::ProjectController;
using sceneforge::project::ProjectInfo;
using sceneforge::project::ProjectPackageService;

namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}
void write(const QString& path, const QByteArray& content)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(content) == content.size(), QStringLiteral("测试文件写入失败"));
}
QJsonObject manifest(const QString& path)
{
    QFile file(QDir(path).filePath(QStringLiteral("manifest.json")));
    require(file.open(QIODevice::ReadOnly), QStringLiteral("无法读取测试清单"));
    return QJsonDocument::fromJson(file.readAll()).object();
}
QString preview(ProjectController& controller, const QString& parent, const QVariantMap& options = {})
{
    require(controller.previewProjectPackage(QUrl::fromLocalFile(parent), options), controller.errorMessage());
    return controller.projectPackagePreview().value(QStringLiteral("targetPath")).toString();
}
void verifyPreviewAndSources()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("临时目录不可用"));
    ProjectController controller;
    require(controller.setLibraryRoot(QDir(temporary.path()).filePath(QStringLiteral("作品库"))), controller.errorMessage());
    require(controller.createProject(QStringLiteral("资料包范围"), QString()), controller.errorMessage());
    const auto projectPath = controller.currentProjectPath();
    const auto external = QDir(temporary.path()).filePath(QStringLiteral("外部原件.fountain"));
    write(external, QByteArray(".INT. ROOM - DAY\n\nImported action.\n"));
    sceneforge::documents::DocumentImportController importer(&controller);
    require(importer.begin(QUrl::fromLocalFile(external)), importer.errorMessage());
    QElapsedTimer timer;
    timer.start();
    while (importer.state() == QStringLiteral("reading") && timer.elapsed() < 10000) {
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(importer.state() == QStringLiteral("review"), importer.errorMessage());
    importer.reviewModel()->reviewAll();
    importer.setAcknowledged(true);
    require(importer.confirm(), importer.errorMessage());
    const auto imported = controller.documentImports().first().toMap();
    const auto originalPath = QDir(projectPath).filePath(imported.value(QStringLiteral("relativePath")).toString());
    const auto mediaPath = QDir(projectPath).filePath(QStringLiteral("media/generated/test.bin"));
    write(mediaPath, QByteArray("media-v1"));
    const auto hiddenPath = QDir(projectPath).filePath(QStringLiteral("media/generated/.hidden.bin"));
    write(hiddenPath, QByteArray("hidden-media"));
    require(controller.createBibleItem(QStringLiteral("character"), QStringLiteral("主角"), QString()), controller.errorMessage());
    const auto bibleId = controller.bibleItems().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.addBibleItemReference(bibleId, QStringLiteral("https://example.invalid/reference"), QStringLiteral("造型参考")), controller.errorMessage());

    require(!controller.confirmProjectPackage(), QStringLiteral("没有预览就创建资料包"));
    require(!controller.previewProjectPackage(QUrl::fromLocalFile(QDir(projectPath).filePath(QStringLiteral("media"))), {}),
        QStringLiteral("允许把资料包放入作品内"));
    const auto cancelled = preview(controller, temporary.path());
    require(!QFileInfo::exists(cancelled) && controller.projectPackagePreview().value(QStringLiteral("mediaCount")).toInt() == 3,
        QStringLiteral("预览创建了输出或媒体数量错误"));
    require(controller.projectPackagePreview().value(QStringLiteral("warnings")).toStringList().join(QLatin1Char('\n')).contains(QStringLiteral("example.invalid/reference")),
        QStringLiteral("外部文字来源未在打包前明确列出"));
    controller.cancelProjectPackagePreview();
    require(!controller.confirmProjectPackage() && !QFileInfo::exists(cancelled), QStringLiteral("取消后仍能创建旧预览"));

    const auto changedMedia = preview(controller, temporary.path());
    write(mediaPath, QByteArray("media-v2"));
    require(!controller.confirmProjectPackage() && !QFileInfo::exists(changedMedia), QStringLiteral("文件变化后仍按旧预览输出"));
    const auto changedDraft = preview(controller, temporary.path());
    require(controller.updateDraftField(QStringLiteral("theme"), QStringLiteral("新主题")), controller.errorMessage());
    require(controller.projectPackagePreview().isEmpty() && !controller.confirmProjectPackage()
        && !QFileInfo::exists(changedDraft), QStringLiteral("作品变更未清除预览"));

    const auto full = preview(controller, temporary.path());
    require(controller.confirmProjectPackage(), controller.errorMessage());
    const auto fullManifest = manifest(full);
    require(fullManifest.value(QStringLiteral("sourceDocuments")).toArray().first().toObject().value(QStringLiteral("status")) == QStringLiteral("included")
        && QFileInfo::exists(QDir(full).filePath(QStringLiteral("media/generated/.hidden.bin"))),
        QStringLiteral("原件状态或隐藏媒体未纳入清单"));

    require(QFile::remove(originalPath), QStringLiteral("无法准备缺失原件"));
    const auto missing = preview(controller, temporary.path());
    require(controller.projectPackagePreview().value(QStringLiteral("warnings")).toStringList().join(QLatin1Char('\n')).contains(QStringLiteral("原件缺失")),
        QStringLiteral("缺失原件未在创建前提示"));
    require(controller.confirmProjectPackage(), controller.errorMessage());
    require(manifest(missing).value(QStringLiteral("sourceDocuments")).toArray().first().toObject().value(QStringLiteral("status")) == QStringLiteral("missing"),
        QStringLiteral("缺失原件未进入清单"));
    QString error;
    QString notice;
    ProjectInfo restored;
    require(ProjectPackageService::restorePackage(missing, controller.libraryRoot(), &restored, &error, {}, &notice), error);
    require(notice.contains(QStringLiteral("原件缺失 1 份")), QStringLiteral("恢复成功时掩盖了原件缺失"));
    require(controller.closeProject() && controller.openProject(restored.path), controller.errorMessage());
    require(controller.operationMessage().contains(QStringLiteral("原件缺失 1 份"))
        && controller.documentImports().size() == 1 && controller.scriptText().contains(QStringLiteral("Imported action.")),
        QStringLiteral("重开没有保留缺失提示、校正记录或正文"));
    const auto importId = imported.value(QStringLiteral("id")).toString();
    const auto restoredRecords = controller.documentImports();
    const auto restoredText = controller.scriptText();
    require(!controller.restoreImportedSource(fullManifest.value(QStringLiteral("sourceProjectId")).toString(),
                importId, QUrl::fromLocalFile(external)), QStringLiteral("切换到同来源副本后仍接受旧作品的恢复操作"));
    require(controller.restoreImportedSource(controller.currentProjectId(), importId, QUrl::fromLocalFile(external))
        && controller.documentImports() == restoredRecords && controller.scriptText() == restoredText,
        QStringLiteral("恢复副本补回原件后改变了导入身份或正文"));
    const auto repairedPackage = preview(controller, temporary.path());
    require(controller.confirmProjectPackage(), controller.errorMessage());
    require(manifest(repairedPackage).value(QStringLiteral("sourceDocuments")).toArray().first().toObject().value(QStringLiteral("status")) == QStringLiteral("included")
        && !QFileInfo::exists(originalPath), QStringLiteral("重新打包没有纳入补回原件，或修改了原作品"));
    ProjectInfo repairedRestore;
    require(ProjectPackageService::restorePackage(repairedPackage, controller.libraryRoot(), &repairedRestore, &error), error);
    require(controller.closeProject() && controller.openProject(repairedRestore.path)
        && !controller.importedSourceUrl(importId).isEmpty()
        && controller.operationMessage().contains(QStringLiteral("恢复时记录")),
        QStringLiteral("二次恢复没有保留补回原件或历史范围提示语义不明"));
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());

    write(originalPath, QByteArray("changed document"));
    require(!controller.previewProjectPackage(QUrl::fromLocalFile(temporary.path()), {})
        && controller.errorMessage().contains(QStringLiteral("无法核验")), QStringLiteral("损坏原件未阻止带媒体预览"));
    const auto excluded = preview(controller, temporary.path(), {{QStringLiteral("media"), false}});
    require(controller.confirmProjectPackage(), controller.errorMessage());
    require(manifest(excluded).value(QStringLiteral("sourceDocuments")).toArray().first().toObject().value(QStringLiteral("status")) == QStringLiteral("omitted_media"),
        QStringLiteral("主动排除媒体被报告为原件齐全"));
    const auto noStory = preview(controller, temporary.path(), {{QStringLiteral("storyAndScript"), false}});
    require(controller.confirmProjectPackage(), controller.errorMessage());
    require(manifest(noStory).value(QStringLiteral("sourceDocuments")).toArray().isEmpty()
        && !QFileInfo::exists(QDir(noStory).filePath(imported.value(QStringLiteral("relativePath")).toString())),
        QStringLiteral("排除故事仍泄漏导入原件记录"));

    auto tampered = fullManifest;
    auto sources = tampered.value(QStringLiteral("sourceDocuments")).toArray();
    auto source = sources.first().toObject();
    source.insert(QStringLiteral("status"), QStringLiteral("missing"));
    sources.replace(0, source);
    tampered.insert(QStringLiteral("sourceDocuments"), sources);
    write(QDir(full).filePath(QStringLiteral("manifest.json")), QJsonDocument(tampered).toJson());
    require(!ProjectPackageService::restorePackage(full, controller.libraryRoot(), &restored, &error),
        QStringLiteral("来源清单不一致仍恢复成功"));
    require(controller.closeProject(), controller.errorMessage());
    require(controller.previewPackageRestore(QUrl::fromLocalFile(missing), QUrl::fromLocalFile(controller.libraryRoot()), {}), controller.errorMessage());
    require(controller.packageRestorePreview().value(QStringLiteral("warnings")).toStringList().join(QLatin1Char('\n')).contains(QStringLiteral("原件缺失")),
        QStringLiteral("恢复确认前未展示缺失原件"));
    controller.cancelPackageRestorePreview();
    require(QDir(temporary.path()).entryList({QStringLiteral("*.partial-*")}, QDir::Dirs).isEmpty(),
        QStringLiteral("失败后残留资料包临时目录"));
}

QByteArray readBytes(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), QStringLiteral("无法读取测试文件"));
    return file.readAll();
}

void verifyRestorePreview()
{
    QTemporaryDir temporary;
    ProjectController controller;
    const auto originalLibrary = QDir(temporary.path()).filePath(QStringLiteral("原资料库"));
    const auto otherLibrary = QDir(temporary.path()).filePath(QStringLiteral("恢复位置"));
    require(QDir().mkpath(otherLibrary) && controller.setLibraryRoot(originalLibrary), controller.errorMessage());
    require(controller.createProject(QStringLiteral("恢复流程验证"), QString()), controller.errorMessage());
    const auto originalId = controller.currentProjectId();
    const auto originalPath = controller.currentProjectPath();
    require(controller.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("保留在新副本中的文字")), controller.errorMessage());
    const auto package = preview(controller, temporary.path(), {{QStringLiteral("media"), false}});
    require(controller.confirmProjectPackage(), controller.errorMessage());
    const auto packageUrl = QUrl::fromLocalFile(package);
    const auto targetUrl = QUrl::fromLocalFile(otherLibrary);
    require(!controller.previewPackageRestore(packageUrl, targetUrl, {}), QStringLiteral("打开作品时接受了恢复预览"));
    require(controller.closeProject(), controller.errorMessage());
    const auto manifestPath = QDir(package).filePath(QStringLiteral("manifest.json"));
    const auto databasePath = QDir(package).filePath(QStringLiteral("project.sqlite"));
    const auto manifestBytes = readBytes(manifestPath);
    const auto databaseBytes = readBytes(databasePath);
    const auto originalDatabase = readBytes(QDir(originalPath).filePath(QStringLiteral("project.sqlite")));
    const auto inspect = [&]() {
        require(controller.previewPackageRestore(packageUrl, targetUrl, QStringLiteral("指定副本")), controller.errorMessage());
        return controller.packageRestorePreview().value(QStringLiteral("targetPath")).toString();
    };
    require(!controller.confirmPackageRestore(), QStringLiteral("没有预览仍允许恢复"));
    const auto cancelledTarget = inspect();
    require(controller.libraryRoot() == originalLibrary && !QFileInfo::exists(cancelledTarget)
        && controller.packageRestorePreview().value(QStringLiteral("omitted")).toStringList().contains(QStringLiteral("媒体文件")),
        QStringLiteral("预览改变资料库、创建目录或遗漏排除范围"));
    controller.cancelPackageRestorePreview();
    require(!controller.confirmPackageRestore() && !QFileInfo::exists(cancelledTarget), QStringLiteral("取消后仍恢复副本"));

    const auto staleTarget = inspect();
    write(manifestPath, manifestBytes + QByteArray("\n"));
    require(!controller.confirmPackageRestore() && !QFileInfo::exists(staleTarget)
        && controller.errorMessage().contains(QStringLiteral("变化")), QStringLiteral("清单变化后仍使用旧预览"));
    write(manifestPath, manifestBytes);
    const auto occupiedTarget = inspect();
    require(QDir().mkpath(occupiedTarget), QStringLiteral("无法准备已占用目录"));
    const auto sentinel = QDir(occupiedTarget).filePath(QStringLiteral("keep.txt"));
    write(sentinel, QByteArray("must keep"));
    require(!controller.confirmPackageRestore() && readBytes(sentinel) == QByteArray("must keep"),
        QStringLiteral("恢复覆盖已占用目标"));

    require(!controller.previewPackageRestore(packageUrl, packageUrl, {}), QStringLiteral("允许恢复到资料包内部"));
    ProjectInfo restored;
    QString error;
    require(!ProjectPackageService::restorePackage(package, package, &restored, &error),
        QStringLiteral("旧恢复接口允许修改资料包"));
    const auto inside = QDir(package).filePath(QStringLiteral("subdirectory"));
    require(QDir().mkpath(inside) && !controller.previewPackageRestore(packageUrl, QUrl::fromLocalFile(inside), {}),
        QStringLiteral("允许恢复到资料包子目录"));

    const auto corruptTarget = inspect();
    write(databasePath, QByteArray("damaged after preview"));
    require(!controller.confirmPackageRestore() && !QFileInfo::exists(corruptTarget)
        && controller.libraryRoot() == originalLibrary, QStringLiteral("损坏文件仍发布副本或切换资料库"));
    write(databasePath, databaseBytes);

    auto invalid = QJsonDocument::fromJson(manifestBytes).object();
    auto records = invalid.value(QStringLiteral("files")).toArray();
    auto duplicated = records.first().toObject();
    duplicated.insert(QStringLiteral("path"), QStringLiteral("PROJECT.SQLITE"));
    records.append(duplicated);
    invalid.insert(QStringLiteral("files"), records);
    write(manifestPath, QJsonDocument(invalid).toJson());
    require(!controller.previewPackageRestore(packageUrl, targetUrl, {}), QStringLiteral("Windows 重复路径未被拒绝"));
    write(manifestPath, manifestBytes);

    inspect();
    controller.refreshProjects();
    require(controller.packageRestorePreview().isEmpty() && !controller.confirmPackageRestore(),
        QStringLiteral("资料库上下文变化未清除旧预览"));
    const auto finalTarget = inspect();
    const auto newId = controller.packageRestorePreview().value(QStringLiteral("projectId")).toString();
    require(controller.confirmPackageRestore(), controller.errorMessage());
    require(controller.libraryRoot() == otherLibrary && controller.projects().size() == 1
        && controller.projects().first().toMap().value(QStringLiteral("path")) == finalTarget
        && controller.openProject(finalTarget), controller.errorMessage());
    require(controller.currentProjectId() == newId && newId != originalId
        && controller.currentProjectName() == QStringLiteral("指定副本")
        && controller.scriptText() == QStringLiteral("保留在新副本中的文字"), QStringLiteral("恢复身份、名称或内容错误"));
    require(controller.closeProject(), controller.errorMessage());
    require(readBytes(manifestPath) == manifestBytes && readBytes(databasePath) == databaseBytes
        && readBytes(QDir(originalPath).filePath(QStringLiteral("project.sqlite"))) == originalDatabase,
        QStringLiteral("恢复改写了唯一备份或原作品"));
    require(QDir(otherLibrary).entryList({QStringLiteral(".restore-*")}, QDir::Dirs | QDir::Hidden).isEmpty(),
        QStringLiteral("失败后残留恢复临时目录"));

    // 旧包没有原件清单时须明确提示未知状态，并保留原有兼容能力。
    auto legacy = QJsonDocument::fromJson(manifestBytes).object();
    legacy.insert(QStringLiteral("version"), 1);
    legacy.remove(QStringLiteral("sourceDocuments"));
    write(manifestPath, QJsonDocument(legacy).toJson());
    inspect();
    require(controller.packageRestorePreview().value(QStringLiteral("warnings")).toStringList().join(QLatin1Char('\n')).contains(QStringLiteral("旧资料包"))
        && controller.confirmPackageRestore(), controller.errorMessage());
}

} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ProjectPackageTests"));
    try {
        verifyPreviewAndSources();
        verifyRestorePreview();
        std::cout << "Project package preview, source audit and recovery passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
