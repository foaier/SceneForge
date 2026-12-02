#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackagecontrol.h"
#include "../src/project/projectpackageinspection.h"
#include "../src/project/projectpackagejob.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;

namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}
void waitUntil(const std::function<bool()>& condition)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 10000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(condition(), QStringLiteral("后台打包未按时完成"));
}
QByteArray digest(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(file.open(QIODevice::ReadOnly) && hash.addData(&file), QStringLiteral("测试文件不可读"));
    return hash.result();
}

void verifyCreation()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("测试目录不可用"));
    const auto library = temporary.filePath(QStringLiteral("资料库"));
    ProjectController controller;
    require(controller.setLibraryRoot(library) && controller.createProject(QStringLiteral("后台打包"), {}), controller.errorMessage());
    require(controller.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("应进入资料包的正文")), controller.errorMessage());
    const auto sourcePath = controller.currentProjectPath();
    const auto mediaPath = QDir(sourcePath).filePath(QStringLiteral("media/generated/example.bin"));
    QFile media(mediaPath);
    const QByteArray chunk(1024 * 1024, 'x');
    const auto writeMedia = [&] {
        require(media.open(QIODevice::WriteOnly | QIODevice::Truncate), QStringLiteral("媒体不可写"));
        for (int i = 0; i < 4; ++i) require(media.write(chunk) == chunk.size(), QStringLiteral("媒体写入失败"));
        media.close();
    };
    writeMedia();
    const auto mediaDigest = digest(mediaPath);
    const auto preview = [&] {
        require(controller.previewProjectPackage(QUrl::fromLocalFile(library), {}), controller.errorMessage());
        return controller.projectPackagePreview().value(QStringLiteral("targetPath")).toString();
    };
    preview();
    ProjectRepository reader;
    QString error;
    require(reader.setLibraryRoot(library, &error), error);
    const auto source = reader.listProjects(nullptr).first();
    const auto token = [&] {
        const auto result = inspectProjectPackage(source, {}, &error);
        require(!result.isEmpty(), error);
        return result.value(QStringLiteral("token")).toString();
    };
    const auto target = [&] { return QDir(library).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".sfpackage")); };
    const auto noTemporary = [&] {
        require(QDir(library).entryList({QStringLiteral("*.partial-*")}, QDir::Dirs | QDir::Hidden).isEmpty(),
            QStringLiteral("取消或失败后残留临时资料包"));
        QStringList issues;
        require(reader.listProjects(&issues).size() == 1 && issues.isEmpty(), QStringLiteral("资料包被误列为作品"));
    };

    // 每个执行阶段都要能撤销；媒体阶段在实际分块复制后触发取消。
    for (const auto& phaseToCancel : {QStringLiteral("核对打包范围"), QStringLiteral("生成作品快照"),
        QStringLiteral("复制并校验媒体"), QStringLiteral("核验来源与打包范围"), QStringLiteral("写入资料包清单")}) {
        bool cancelled = false;
        bool reached = false;
        ProjectPackageControl control;
        control.cancelled = [&] { return cancelled; };
        control.progress = [&](const QString& phase, int percent) {
            if (phase == QStringLiteral("核验来源与打包范围")) {
                QStringList issues;
                require(reader.listProjects(&issues).size() == 1 && issues.isEmpty(), QStringLiteral("临时资料包出现在作品列表"));
            }
            if (phase == phaseToCancel && (phase != QStringLiteral("复制并校验媒体") || percent > 0))
                cancelled = reached = true;
        };
        const auto destination = target();
        require(!ProjectPackageService::createPackage(source, destination, ProjectPackageContents{}, &error, token(), &control)
            && reached && error == QStringLiteral("资料包创建已取消。") && !QFileInfo::exists(destination), error);
        noTemporary();
    }
    ProjectPackageControl beforePublish;
    beforePublish.beginPublish = [] { return false; };
    const auto blockedTarget = target();
    require(!ProjectPackageService::createPackage(source, blockedTarget, ProjectPackageContents{}, &error, token(), &beforePublish)
        && !QFileInfo::exists(blockedTarget), QStringLiteral("发布前取消仍生成了资料包"));
    noTemporary();

    bool changed = false;
    ProjectPackageControl changeMedia;
    changeMedia.progress = [&](const QString& phase, int) {
        if (phase == QStringLiteral("复制并校验媒体") && !changed) {
            changed = true;
            require(media.open(QIODevice::Append) && media.write("change") == 6, QStringLiteral("变化样本准备失败"));
            media.close();
        }
    };
    const auto changedTarget = target();
    require(!ProjectPackageService::createPackage(source, changedTarget, ProjectPackageContents{}, &error, token(), &changeMedia)
        && changed && error.contains(QStringLiteral("变化")) && !QFileInfo::exists(changedTarget),
        QStringLiteral("媒体范围变化仍发布了资料包"));
    writeMedia();
    noTemporary();

    bool publishing = false;
    bool lateCancel = false;
    ProjectPackageControl afterPublish;
    afterPublish.cancelled = [&] { return lateCancel; };
    afterPublish.beginPublish = [&] { publishing = true; return true; };
    afterPublish.progress = [&](const QString&, int) { if (publishing) lateCancel = true; };
    const auto existingPackage = target();
    require(ProjectPackageService::createPackage(source, existingPackage, ProjectPackageContents{}, &error, token(), &afterPublish)
        && lateCancel, error);
    const auto existingDigest = digest(QDir(existingPackage).filePath(QStringLiteral("project.sqlite")));
    noTemporary();

    const auto cancelledTarget = preview();
    require(controller.startProjectPackage() && controller.packageCreateBusy(), controller.errorMessage());
    require(!controller.startProjectPackage() && !controller.confirmProjectPackage() && !controller.closeProject()
        && !controller.renameProject(QStringLiteral("禁止改名")) && !controller.setLibraryRoot(temporary.path())
        && !controller.startPackageRestore(), QStringLiteral("打包运行期间允许重入或切换作品"));
    require(controller.cancelProjectPackage() && !controller.cancelProjectPackage(), QStringLiteral("取消重复受理"));
    waitUntil([&] { return !controller.packageCreateBusy(); });
    require(controller.packageCreateStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && !QFileInfo::exists(cancelledTarget) && controller.hasOpenProject(), QStringLiteral("取消状态错误或影响了打开的作品"));
    noTemporary();

    const auto draftChangedTarget = preview();
    require(controller.startProjectPackage(), controller.errorMessage());
    require(controller.updateDraftField(QStringLiteral("theme"), QStringLiteral("保留用户的新主题")), controller.errorMessage());
    waitUntil([&] { return !controller.packageCreateBusy(); });
    require(controller.packageCreateStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && controller.packageCreateStatus().value(QStringLiteral("contentChanged")).toBool()
        && !QFileInfo::exists(draftChangedTarget) && controller.briefTheme() == QStringLiteral("保留用户的新主题"),
        QStringLiteral("创作内容变化没有取消旧打包，或撤销了用户修改"));

    const auto occupiedTarget = preview();
    require(controller.startProjectPackage(), controller.errorMessage());
    require(QDir().mkpath(occupiedTarget), QStringLiteral("无法准备占用目标"));
    QFile sentinel(QDir(occupiedTarget).filePath(QStringLiteral("keep.txt")));
    require(sentinel.open(QIODevice::WriteOnly) && sentinel.write("keep") == 4, QStringLiteral("占用文件写入失败"));
    sentinel.close();
    waitUntil([&] { return !controller.packageCreateBusy(); });
    require(controller.packageCreateStatus().value(QStringLiteral("state")) == QStringLiteral("failed")
        && QFileInfo::exists(sentinel.fileName()), QStringLiteral("覆盖了已占用目标"));

    const auto successTarget = preview();
    int ticks = 0;
    QStringList phases;
    QTimer heartbeat;
    heartbeat.setInterval(0);
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; });
    heartbeat.start();
    const auto connection = QObject::connect(&controller, &ProjectController::packageCreateChanged, [&] {
        phases.append(controller.packageCreateStatus().value(QStringLiteral("phase")).toString());
    });
    require(controller.startProjectPackage(), controller.errorMessage());
    waitUntil([&] { return !controller.packageCreateBusy(); });
    heartbeat.stop();
    QObject::disconnect(connection);
    require(controller.packageCreateStatus().value(QStringLiteral("state")) == QStringLiteral("completed"), controller.errorMessage());
    require(ticks > 1 && phases.contains(QStringLiteral("复制并校验媒体"))
        && phases.contains(QStringLiteral("生成作品快照")) && controller.currentProjectPath() == sourcePath,
        QStringLiteral("后台打包未释放事件循环、缺少进度或改变打开的作品"));
    noTemporary();
    require(digest(mediaPath) == mediaDigest && digest(QDir(existingPackage).filePath(QStringLiteral("project.sqlite"))) == existingDigest,
        QStringLiteral("原媒体或已有资料包被改变"));
    const auto restoreRoot = temporary.filePath(QStringLiteral("恢复检查"));
    require(QDir().mkpath(restoreRoot), QStringLiteral("恢复检查目录不可用"));
    ProjectInfo restored;
    require(ProjectPackageService::restorePackage(successTarget, restoreRoot, &restored, &error), error);
    require(digest(QDir(restored.path).filePath(QStringLiteral("media/generated/example.bin"))) == mediaDigest,
        QStringLiteral("新资料包恢复后媒体不同"));
    require(controller.closeProject() && controller.setLibraryRoot(restoreRoot) && controller.openProject(restored.path), controller.errorMessage());
    require(controller.scriptText() == QStringLiteral("应进入资料包的正文") && controller.briefTheme() == QStringLiteral("保留用户的新主题"),
        QStringLiteral("新资料包没有保留重新确认后的内容"));
    require(controller.closeProject(), controller.errorMessage());
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ProjectPackageCreateTests"));
    try {
        verifyCreation();
        std::cout << "Background package creation, cancellation and round trip passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
