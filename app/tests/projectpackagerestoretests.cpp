#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/projectpackagecontrol.h"
#include "../src/project/projectpackagejob.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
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
QByteArray digest(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(file.open(QIODevice::ReadOnly) && hash.addData(&file), QStringLiteral("测试文件无法读取"));
    return hash.result();
}
void waitUntil(const std::function<bool()>& completed)
{
    QElapsedTimer deadline;
    deadline.start();
    while (!completed() && deadline.elapsed() < 10000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(completed(), QStringLiteral("后台恢复没有按时完成"));
}

void verifyBackgroundRestore()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法准备临时目录"));
    ProjectController controller;
    const auto originalLibrary = temporary.filePath(QStringLiteral("原资料库"));
    const auto targetLibrary = temporary.filePath(QStringLiteral("恢复资料库"));
    require(QDir().mkpath(targetLibrary) && controller.setLibraryRoot(originalLibrary), controller.errorMessage());
    require(controller.createProject(QStringLiteral("后台恢复测试"), {}), controller.errorMessage());
    const auto originalProject = controller.currentProjectPath();
    const auto sourceMedia = QDir(originalProject).filePath(QStringLiteral("media/generated/fixture.bin"));
    QFile media(sourceMedia);
    const QByteArray chunk(1024 * 1024, 'x');
    require(media.open(QIODevice::WriteOnly), QStringLiteral("无法准备媒体"));
    for (int i = 0; i < 4; ++i) require(media.write(chunk) == chunk.size(), QStringLiteral("媒体写入失败"));
    media.close();
    require(controller.previewProjectPackage(QUrl::fromLocalFile(temporary.path()), {}), controller.errorMessage());
    const auto package = controller.projectPackagePreview().value(QStringLiteral("targetPath")).toString();
    require(controller.confirmProjectPackage() && controller.closeProject(), controller.errorMessage());
    const auto packageDigest = digest(QDir(package).filePath(QStringLiteral("manifest.json")));
    const auto databaseDigest = digest(QDir(package).filePath(QStringLiteral("project.sqlite")));
    const auto sourceDigest = digest(sourceMedia);
    const auto inspect = [&] {
        require(controller.previewPackageRestore(QUrl::fromLocalFile(package), QUrl::fromLocalFile(targetLibrary), {}), controller.errorMessage());
        return controller.packageRestorePreview().value(QStringLiteral("targetPath")).toString();
    };
    const auto noTemporaryFiles = [&] {
        require(QDir(targetLibrary).entryList({QStringLiteral(".restore-*")}, QDir::Dirs | QDir::Hidden).isEmpty(),
            QStringLiteral("取消或失败后遗留临时副本"));
    };

    // 在实际校验、分块复制、复制后校验及最终发布前分别取消，检查所有退出路径。
    for (const auto& cancelPhase : {QStringLiteral("校验资料包文件"), QStringLiteral("复制资料包文件"),
                                   QStringLiteral("核验复制后的文件"), QStringLiteral("核对来源记录与作品数据")}) {
        bool cancelled = false;
        bool reached = false;
        ProjectPackageControl control;
        control.cancelled = [&] { return cancelled; };
        control.progress = [&](const QString& phase, int percent) {
            if (phase == QStringLiteral("核对来源记录与作品数据")) {
                ProjectRepository reader;
                QString error;
                QStringList issues;
                require(reader.setLibraryRoot(targetLibrary, &error), error);
                require(reader.listProjects(&issues).isEmpty() && issues.isEmpty(),
                    QStringLiteral("未发布的临时副本泄漏到作品列表"));
            }
            if (phase == cancelPhase && (percent > 0 || percent == -1)) cancelled = reached = true;
        };
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QString error;
        require(!ProjectPackageService::restorePackage(package, targetLibrary, nullptr, &error, {}, nullptr, {}, id, &control)
            && reached && error == QStringLiteral("资料包恢复已取消。")
            && !QFileInfo::exists(QDir(targetLibrary).filePath(id)), error);
        noTemporaryFiles();
    }
    ProjectPackageControl beforePublish;
    beforePublish.beginPublish = [] { return false; };
    QString error;
    require(!ProjectPackageService::restorePackage(package, targetLibrary, nullptr, &error, {}, nullptr, {}, {}, &beforePublish)
        && error == QStringLiteral("资料包恢复已取消。"), QStringLiteral("发布前未尊重取消门槛"));
    noTemporaryFiles();

    // 首次校验后源媒体发生变化，复制后核验仍须拒绝发布。
    const auto packageMedia = QDir(package).filePath(QStringLiteral("media/generated/fixture.bin"));
    const auto writePackageMedia = [&](char value) {
        QFile file(packageMedia);
        require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), QStringLiteral("媒体不可写"));
        const QByteArray bytes(1024 * 1024, value);
        for (int i = 0; i < 4; ++i) require(file.write(bytes) == bytes.size(), QStringLiteral("测试媒体写入失败"));
    };
    bool changedDuringCopy = false;
    ProjectPackageControl changeSource;
    changeSource.progress = [&](const QString& phase, int) {
        if (phase == QStringLiteral("复制资料包文件") && !changedDuringCopy) {
            changedDuringCopy = true;
            writePackageMedia('y');
        }
    };
    require(!ProjectPackageService::restorePackage(package, targetLibrary, nullptr, &error, {}, nullptr, {}, {}, &changeSource)
        && changedDuringCopy && error.contains(QStringLiteral("校验失败")), QStringLiteral("复制期间源文件变化未被拦截"));
    writePackageMedia('x');
    noTemporaryFiles();

    // 发布已获准后，以发布结果为准，不能将成功副本报告为取消。
    const auto publishingLibrary = temporary.filePath(QStringLiteral("发布边界"));
    require(QDir().mkpath(publishingLibrary), QStringLiteral("发布边界目录不可用"));
    bool publishing = false;
    bool lateCancel = false;
    ProjectPackageControl afterPublish;
    afterPublish.cancelled = [&] { return lateCancel; };
    afterPublish.beginPublish = [&] { publishing = true; return true; };
    afterPublish.progress = [&](const QString&, int) { if (publishing) lateCancel = true; };
    ProjectInfo published;
    require(ProjectPackageService::restorePackage(package, publishingLibrary, &published, &error, {}, nullptr, {}, {}, &afterPublish)
        && publishing && lateCancel && QFileInfo::exists(QDir(published.path).filePath(QStringLiteral("project.sqlite"))),
        QStringLiteral("已发布副本被误报为取消"));

    // 发起后立即取消可在任务启动前生效，同时阻止重入和资料库切换。
    const auto cancelledTarget = inspect();
    require(controller.startPackageRestore() && controller.packageRestoreBusy(), controller.errorMessage());
    require(!controller.startPackageRestore() && !controller.confirmPackageRestore()
        && !controller.setLibraryRoot(targetLibrary) && !controller.openProject(originalProject)
        && !controller.createProject(QStringLiteral("不应创建"), {})
        && !controller.restoreProjectPackage(package), QStringLiteral("后台恢复期间允许并发修改作品上下文"));
    require(controller.cancelPackageRestore() && !controller.cancelPackageRestore(), QStringLiteral("取消请求不是单次消费"));
    waitUntil([&] { return !controller.packageRestoreBusy(); });
    require(controller.packageRestoreStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && controller.libraryRoot() == originalLibrary && !QFileInfo::exists(cancelledTarget), QStringLiteral("取消被误报为成功或切换了资料库"));
    noTemporaryFiles();

    // 确认后篡改清单，后台失败必须可重试，且不能发布旧预览。
    const auto failedTarget = inspect();
    const auto manifestPath = QDir(package).filePath(QStringLiteral("manifest.json"));
    QFile manifest(manifestPath);
    require(manifest.open(QIODevice::ReadOnly), QStringLiteral("清单不可读"));
    const auto manifestBytes = manifest.readAll();
    manifest.close();
    require(controller.startPackageRestore(), controller.errorMessage());
    require(manifest.open(QIODevice::Append) && manifest.write("\n") == 1, QStringLiteral("无法准备变化清单"));
    manifest.close();
    waitUntil([&] { return !controller.packageRestoreBusy(); });
    require(controller.packageRestoreStatus().value(QStringLiteral("state")) == QStringLiteral("failed")
        && !QFileInfo::exists(failedTarget) && controller.libraryRoot() == originalLibrary,
        QStringLiteral("后台任务接受了过期清单"));
    require(manifest.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && manifest.write(manifestBytes) == manifestBytes.size(), QStringLiteral("无法恢复测试清单"));
    manifest.close();

    const auto successfulTarget = inspect();
    int eventTicks = 0;
    QTimer heartbeat;
    heartbeat.setInterval(0);
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++eventTicks; });
    heartbeat.start();
    QStringList phases;
    const auto progressConnection = QObject::connect(&controller, &ProjectController::packageRestoreChanged, [&] {
        phases.append(controller.packageRestoreStatus().value(QStringLiteral("phase")).toString());
    });
    require(controller.startPackageRestore(), controller.errorMessage());
    waitUntil([&] { return !controller.packageRestoreBusy(); });
    heartbeat.stop();
    QObject::disconnect(progressConnection);
    require(eventTicks > 1 && phases.contains(QStringLiteral("复制资料包文件"))
        && phases.contains(QStringLiteral("核验复制后的文件")), QStringLiteral("后台执行没有释放事件循环或没有分阶段进度"));
    require(controller.packageRestoreStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && controller.libraryRoot() == targetLibrary && controller.projects().size() == 1
        && controller.openProject(successfulTarget), controller.errorMessage());
    require(controller.closeProject(), controller.errorMessage());
    require(digest(sourceMedia) == sourceDigest && digest(manifestPath) == packageDigest
        && digest(QDir(package).filePath(QStringLiteral("project.sqlite"))) == databaseDigest
        && digest(QDir(successfulTarget).filePath(QStringLiteral("media/generated/fixture.bin"))) == sourceDigest,
        QStringLiteral("后台恢复改变源文件或丢失副本媒体"));
    noTemporaryFiles();

    // 对象离开作用域时必须等待工作线程退出，不能留下仍在写文件的任务。
    const auto destroyedTarget = inspect();
    const auto preview = controller.packageRestorePreview();
    {
        ProjectPackageJob job;
        require(job.start(PackageRestoreRequest{package, targetLibrary, QStringLiteral("退出测试"), preview.value(QStringLiteral("token")).toString(),
            preview.value(QStringLiteral("projectId")).toString()}), QStringLiteral("退出测试启动失败"));
    }
    QCoreApplication::processEvents();
    require(!QFileInfo::exists(destroyedTarget), QStringLiteral("已销毁的恢复任务仍在发布文件"));
    noTemporaryFiles();
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ProjectPackageRestoreTests"));
    try {
        verifyBackgroundRestore();
        std::cout << "Background restore, cancellation and progress passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
