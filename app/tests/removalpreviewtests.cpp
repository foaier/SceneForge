#include "../src/project/projectcontroller.h"
#include "../src/project/projectlifecycleservice.h"
#include "../src/project/projectpackagecontrol.h"
#include "../src/project/projectpackagejob.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;

namespace {
void require(bool condition, const QString& message,
             const std::source_location& where = std::source_location::current())
{
    if (!condition) throw std::runtime_error((QStringLiteral("line %1: ").arg(where.line()) + message).toStdString());
}
void waitUntil(const std::function<bool()>& condition,
               const std::source_location& where = std::source_location::current())
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 10000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(condition(), QStringLiteral("移除范围检查未按时结束（已等待 %1 ms）").arg(timer.elapsed()), where);
}
void write(const QString& path, const QByteArray& data)
{
    require(QDir().mkpath(QFileInfo(path).absolutePath()), QStringLiteral("创建测试目录失败"));
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), QStringLiteral("写入测试文件失败"));
}
QByteArray digest(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(file.open(QIODevice::ReadOnly) && hash.addData(&file), QStringLiteral("读取测试文件失败"));
    return hash.result();
}
void verifyPreview()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("测试目录不可用"));
    const auto library = temporary.filePath(QStringLiteral("作品库"));
    ProjectController controller;
    require(controller.setLibraryRoot(library) && controller.createProject(QStringLiteral("移除范围"), {}), controller.errorMessage());
    const auto source = controller.currentProjectPath();
    const auto id = controller.currentProjectId();
    require(!controller.startRemovalPreview(source), QStringLiteral("检查了当前打开的作品"));
    require(controller.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("检查不能改写的剧本")), controller.errorMessage());
    controller.retrySave();
    waitUntil([&] { return controller.saveStatus() == QStringLiteral("saved"); });
    require(controller.closeProject(), controller.errorMessage());
    const auto media = QDir(source).filePath(QStringLiteral("media/generated/video.bin"));
    const auto note = QDir(source).filePath(QStringLiteral("notes.txt"));
    const auto database = QDir(source).filePath(QStringLiteral("project.sqlite"));
    write(media, QByteArray(4 * 1024 * 1024, 'v'));
    write(note, QByteArray("retain this note"));
    write(QDir(source).filePath(QStringLiteral("exports/output.bin")), QByteArray(2 * 1024 * 1024, 'e'));
    write(QDir(source).filePath(QStringLiteral("temp/cache.bin")), QByteArray("cache also removed"));
    for (int index = 0; index < 12; ++index)
        write(QDir(source).filePath(QStringLiteral("media/generated/small-%1.bin").arg(index)), QByteArray(128 * 1024, 's'));
    const auto originalDatabase = digest(database);
    const auto originalMedia = digest(media);
    const auto originalNote = digest(note);
    QString error;
    const auto expected = ProjectLifecycleService::removalPreview(library, source, &error);
    require(!expected.isEmpty(), error);
    const auto unchanged = [&] {
        require(QFileInfo::exists(source) && !QFileInfo::exists(QDir(source).filePath(QStringLiteral(".sceneforge.lock")))
            && digest(database) == originalDatabase && digest(media) == originalMedia && digest(note) == originalNote,
            QStringLiteral("范围检查改写了作品或留下锁文件"));
        require(QDir(library).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).size() == 1,
            QStringLiteral("范围检查创建了副本或资料包"));
    };
    const auto begin = [&] {
        require(controller.startRemovalPreview(source), controller.errorMessage());
        require(controller.removalPreviewBusy() && controller.projectRemovalPreview().isEmpty(),
            QStringLiteral("检查仍同步执行或保留了旧移除确认"));
    };
    const auto settle = [&] { waitUntil([&] { return !controller.removalPreviewBusy(); }); };

    // 各阶段取消须丢弃整个范围；不能返回只检查了一部分的删除清单。
    for (const auto& wanted : {QStringLiteral("打开待检查作品"), QStringLiteral("扫描移除范围"),
        QStringLiteral("核验移除文件"), QStringLiteral("核验移除数据库"), QStringLiteral("移除范围检查完成")}) {
        bool cancelled = false;
        ProjectPackageControl control;
        control.cancelled = [&] { return cancelled; };
        control.progress = [&](const QString& phase, int percent) {
            if (phase == wanted && (phase != QStringLiteral("核验移除文件") || percent > 0)) cancelled = true;
        };
        require(ProjectLifecycleService::removalPreview(library, source, &error, &control).isEmpty()
            && cancelled && error.contains(QStringLiteral("已取消")), wanted + error);
        unchanged();
    }
    begin();
    require(!controller.startRemovalPreview(source) && !controller.previewProjectRemoval(source)
        && !controller.confirmProjectRemoval() && !controller.openProject(source)
        && !controller.setLibraryRoot(temporary.path()) && !controller.duplicateProject(source)
        && !controller.setProjectArchived(source, true) && !controller.createProject(QStringLiteral("不得创建"), {})
        && !controller.startRemovalBackup(QUrl::fromLocalFile(temporary.path()))
        && !controller.startProjectPackage() && !controller.startPackageRestore(),
        QStringLiteral("检查时接受了重入、移除、备份或资料库修改"));
    require(controller.cancelRemovalPreview() && !controller.cancelRemovalPreview(), QStringLiteral("取消处理不正确"));
    settle();
    require(controller.removalPreviewStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && controller.projectRemovalPreview().isEmpty() && !controller.confirmProjectRemoval(), QStringLiteral("取消后仍可移除"));
    unchanged();

    begin();
    controller.cancelProjectRemoval();
    settle();
    require(controller.projectRemovalPreview().isEmpty(), QStringLiteral("关闭窗口后旧预览复活"));

    ProjectRepository holder;
    ProjectInfo held;
    require(holder.setLibraryRoot(library, &error) && holder.openProject(source, &held, &error), error);
    begin();
    settle();
    require(controller.removalPreviewStatus().value(QStringLiteral("state")) == QStringLiteral("failed")
        && controller.projectRemovalPreview().isEmpty() && !controller.errorMessage().isEmpty(), QStringLiteral("未拒绝被占用的作品"));
    holder.closeProject();

    int ticks = 0;
    QStringList phases;
    QTimer heartbeat;
    heartbeat.setInterval(0);
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; });
    QObject::connect(&controller, &ProjectController::removalPreviewChanged, [&] {
        phases.append(controller.removalPreviewStatus().value(QStringLiteral("phase")).toString());
    });
    heartbeat.start();
    begin();
    settle();
    heartbeat.stop();
    require(controller.removalPreviewStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && ticks > 1 && phases.contains(QStringLiteral("扫描移除范围")) && phases.contains(QStringLiteral("核验移除文件"))
        && phases.contains(QStringLiteral("核验移除数据库")), QStringLiteral("后台检查缺少进度、结果或阻塞界面事件"));
    auto actual = controller.projectRemovalPreview();
    actual.remove(QStringLiteral("backupNeedsReview"));
    require(actual == expected && actual.value(QStringLiteral("id")) == id
        && actual.value(QStringLiteral("files")).toStringList().contains(QStringLiteral("temp/cache.bin")),
        QStringLiteral("后台移除范围与同步结果不同，或遗漏缓存等待移除文件"));
    unchanged();

    // 完成检查不授权后续变化；确认移除必须重新核对实际范围。
    write(note, QByteArray("new material after preview"));
    require(!controller.confirmProjectRemoval() && QFileInfo::exists(source)
        && controller.errorMessage().contains(QStringLiteral("范围已变化")), QStringLiteral("旧预览移除了更新后的作品"));
    write(note, QByteArray("retain this note"));

    // 后台已返回，界面接收前取消仍有效。
    ProjectPackageJob late;
    require(late.start(RemovalPreviewRequest{library, source}), QStringLiteral("未启动迟到结果验证"));
    auto* thread = late.findChild<QThread*>();
    require(thread != nullptr, QStringLiteral("未建立检查线程"));
    bool cancelledAfterRead = false;
    QObject::connect(thread, &QThread::started, &late, [&] { thread->wait(); cancelledAfterRead = late.cancel(); }, Qt::QueuedConnection);
    waitUntil([&] { return !late.busy(); });
    require(cancelledAfterRead && late.preview().isEmpty()
        && late.status().value(QStringLiteral("state")) == QStringLiteral("cancelled"), QStringLiteral("迟到结果覆盖取消"));

    begin();
    auto* controllerThread = controller.findChildren<QThread*>().last();
    require(controllerThread != nullptr, QStringLiteral("控制器未建立后台检查"));
    const auto relocated = source + QStringLiteral("-moved");
    bool moved = false;
    QObject::connect(controllerThread, &QThread::started, &controller, [&] {
        controllerThread->wait();
        moved = QDir().rename(source, relocated);
    }, Qt::QueuedConnection);
    settle();
    require(moved && controller.projectRemovalPreview().isEmpty()
        && controller.removalPreviewStatus().value(QStringLiteral("state")) == QStringLiteral("failed"),
        QStringLiteral("检查后位置变化仍可使用旧预览"));
    require(QDir().rename(relocated, source), QStringLiteral("还原测试位置失败"));
    begin();
    settle();
    require(!controller.projectRemovalPreview().isEmpty() && controller.errorMessage().isEmpty(), controller.errorMessage());
    unchanged();
    require(!controller.startRemovalPreview(temporary.path()) && controller.projectRemovalPreview().isEmpty(),
        QStringLiteral("无效来源留下旧确认"));
    require(controller.openProject(source) && controller.scriptText() == QStringLiteral("检查不能改写的剧本"), controller.errorMessage());
    require(controller.closeProject(), controller.errorMessage());
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("RemovalPreviewTests"));
    try {
        verifyPreview();
        std::cout << "Removal inspection, cancellation, stale results and source preservation passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
