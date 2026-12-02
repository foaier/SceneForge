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
#include <QProcess>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <atomic>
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
    require(condition(), QStringLiteral("移除任务未按时结束（%1 ms）").arg(timer.elapsed()), where);
}
void write(const QString& path, const QByteArray& data)
{
    require(QDir().mkpath(QFileInfo(path).absolutePath()), QStringLiteral("测试目录创建失败"));
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), QStringLiteral("测试文件写入失败"));
}
QByteArray digest(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(file.open(QIODevice::ReadOnly) && hash.addData(&file), QStringLiteral("测试文件不可读"));
    return hash.result();
}
void verifyRemoval()
{
    QTemporaryDir temporary;
    const auto library = temporary.filePath(QStringLiteral("作品库"));
    const auto movedPath = temporary.filePath(QStringLiteral("模拟回收站作品"));
    QSemaphore finishSystemCall;
    std::atomic<bool> entered = false;
    std::atomic<bool> succeeded = false;
    std::atomic<int> calls = 0;
    ProjectController controller(nullptr, [&](const QString& path, QString* error) {
        ++calls;
        entered = true;
        if (!finishSystemCall.tryAcquire(1, 5000)) { *error = QStringLiteral("测试系统操作等待超时"); return false; }
        if (!succeeded) { *error = QStringLiteral("模拟系统拒绝访问"); return false; }
        return QDir().rename(path, movedPath);
    });
    require(controller.setLibraryRoot(library) && controller.createProject(QStringLiteral("后台移除"), {}), controller.errorMessage());
    const auto source = controller.currentProjectPath();
    require(controller.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("取消时必须保留的剧本")), controller.errorMessage());
    controller.retrySave();
    waitUntil([&] { return controller.saveStatus() == QStringLiteral("saved"); });
    require(controller.closeProject(), controller.errorMessage());
    const auto media = QDir(source).filePath(QStringLiteral("media/generated/media.bin"));
    const auto note = QDir(source).filePath(QStringLiteral("notes.txt"));
    write(media, QByteArray(4 * 1024 * 1024, 'm'));
    write(note, QByteArray("unchanged"));
    const auto databaseDigest = digest(QDir(source).filePath(QStringLiteral("project.sqlite")));
    const auto mediaDigest = digest(media);
    const auto originalNote = digest(note);
    const auto preview = [&] {
        require(controller.previewProjectRemoval(source), controller.errorMessage());
        return controller.projectRemovalPreview();
    };
    const auto settle = [&] { waitUntil([&] { return !controller.projectRemovalBusy(); }); };
    const auto unchanged = [&] {
        require(QFileInfo::exists(source) && digest(QDir(source).filePath(QStringLiteral("project.sqlite"))) == databaseDigest
            && digest(media) == mediaDigest && digest(note) == originalNote, QStringLiteral("移除取消或失败改变了作品内容"));
        require(QDir(library).entryList({QStringLiteral(".sceneforge-access-*.lock")}, QDir::Files | QDir::Hidden).isEmpty(),
            QStringLiteral("任务结束遗留访问锁"));
    };
    // 检查每个可取消阶段；模拟回收站不应被调用。
    for (const auto& phase : {QStringLiteral("复核待移除作品"), QStringLiteral("扫描移除范围"),
        QStringLiteral("核验移除文件"), QStringLiteral("核验移除数据库"), QStringLiteral("准备移到系统回收站")}) {
        bool cancelled = false;
        bool systemCalled = false;
        ProjectPackageControl control;
        control.cancelled = [&] { return cancelled; };
        control.progress = [&](const QString& current, int percent) {
            if (phase == current && (phase != QStringLiteral("核验移除文件") || percent > 0)) cancelled = true;
        };
        QString error;
        require(!ProjectLifecycleService::removeProject(library, preview(), &error, &control,
            [&](const QString&, QString*) { systemCalled = true; return false; })
            && cancelled && !systemCalled && error == QStringLiteral("作品移除已取消。"), phase + error);
        unchanged();
    }
    QString error;
    ProjectPackageControl rejected;
    rejected.beginPublish = [] { return false; };
    require(!ProjectLifecycleService::removeProject(library, preview(), &error, &rejected,
        [&](const QString&, QString*) { ++calls; return false; }) && calls == 0, QStringLiteral("拒绝提交后仍执行了系统移除"));
    require(!controller.startRemovalBackup(QUrl::fromLocalFile(source)) && !controller.startProjectRemoval(),
        QStringLiteral("备份失败后沿用旧删除确认"));
    preview();
    require(controller.startProjectRemoval() && controller.projectRemovalBusy() && controller.projectRemovalPreview().isEmpty(), controller.errorMessage());
    require(!controller.startProjectRemoval() && !controller.confirmProjectRemoval() && !controller.startRemovalPreview(source)
        && !controller.startRemovalBackup(QUrl::fromLocalFile(temporary.path())) && !controller.startPackageRestore()
        && !controller.setLibraryRoot(temporary.path()) && !controller.openProject(source) && !controller.duplicateProject(source),
        QStringLiteral("运行期间允许重复移除或切换作品"));
    require(controller.cancelProjectRemovalTask() && !controller.cancelProjectRemovalTask(), QStringLiteral("取消未被正确接受"));
    settle();
    require(calls == 0 && controller.projectRemovalStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && !controller.startProjectRemoval(), QStringLiteral("取消后仍移动或恢复旧删除权限"));
    unchanged();

    preview();
    require(controller.startProjectRemoval(), controller.errorMessage());
    controller.cancelProjectRemoval();
    settle();
    require(controller.projectRemovalPreview().isEmpty() && calls == 0, QStringLiteral("关闭后旧确认复活"));

    preview();
    write(note, QByteArray("changed before removal"));
    require(controller.startProjectRemoval(), controller.errorMessage());
    settle();
    require(calls == 0 && controller.projectRemovalStatus().value(QStringLiteral("state")) == QStringLiteral("failed")
        && controller.errorMessage().contains(QStringLiteral("范围已变化")), QStringLiteral("未拒绝过期范围"));
    write(note, QByteArray("unchanged"));
    preview();
    ProjectRepository holder;
    ProjectInfo held;
    require(holder.setLibraryRoot(library, &error) && holder.openProject(source, &held, &error), error);
    require(controller.startProjectRemoval(), controller.errorMessage());
    settle();
    require(calls == 0 && controller.projectRemovalStatus().value(QStringLiteral("state")) == QStringLiteral("failed"), QStringLiteral("移除了已打开作品"));
    holder.closeProject();

    int ticks = 0;
    QTimer heartbeat;
    heartbeat.setInterval(0);
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; });
    heartbeat.start();
    preview();
    require(controller.startProjectRemoval(), controller.errorMessage());
    waitUntil([&] { return entered.load(); });
    require(!controller.cancelProjectRemovalTask() && !controller.projectRemovalStatus().value(QStringLiteral("canCancel")).toBool()
        && controller.projectRemovalBusy(), QStringLiteral("系统操作开始后仍接受取消"));
    ProjectRepository competitor;
    require(competitor.setLibraryRoot(library, &error) && !competitor.openProject(source, nullptr, &error)
        && error.contains(QStringLiteral("打开或移除")), QStringLiteral("释放内部锁后另一实例可打开待移除目录"));
    QProcess otherProcess;
    otherProcess.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--expect-open-blocked"), library, source});
    require(otherProcess.waitForFinished(4000) && otherProcess.exitStatus() == QProcess::NormalExit && otherProcess.exitCode() == 0,
        QStringLiteral("其他进程未受到目录外访问锁保护"));
    finishSystemCall.release();
    settle();
    heartbeat.stop();
    require(ticks > 1 && controller.projectRemovalStatus().value(QStringLiteral("state")) == QStringLiteral("failed")
        && controller.errorMessage().contains(QStringLiteral("核对原位置与回收站"))
        && !controller.errorMessage().contains(QStringLiteral("保持不变")) && !controller.startProjectRemoval(),
        QStringLiteral("系统失败被当作取消/成功或保留旧确认"));
    unchanged();
    require(competitor.openProject(source, &held, &error), error);
    competitor.closeProject();

    // 系统返回成功但源目录仍存在，或移动后返回失败，都不能报告完整移除成功。
    require(!ProjectLifecycleService::removeProject(library, preview(), &error, nullptr,
        [](const QString&, QString*) { return true; }) && QFileInfo::exists(source), QStringLiteral("虚假的系统成功被接受"));
    const auto uncertainPath = temporary.filePath(QStringLiteral("结果不确定"));
    require(!ProjectLifecycleService::removeProject(library, preview(), &error, nullptr,
        [&](const QString& path, QString*) { require(QDir().rename(path, uncertainPath), QStringLiteral("模拟移动失败")); return false; })
        && error.contains(QStringLiteral("核对原位置与回收站")), QStringLiteral("部分结果被宣称保持不变"));
    require(QDir().rename(uncertainPath, source), QStringLiteral("还原模拟目录失败"));

    entered = false;
    succeeded = true;
    preview();
    require(controller.startProjectRemoval(), controller.errorMessage());
    waitUntil([&] { return entered.load(); });
    // 窗口即使此时关闭，也必须按系统实际结果更新作品列表。
    controller.cancelProjectRemoval();
    finishSystemCall.release();
    settle();
    require(controller.projectRemovalStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && controller.projects().isEmpty() && !QFileInfo::exists(source) && QFileInfo::exists(movedPath)
        && controller.projectRemovalPreview().isEmpty() && !controller.startProjectRemoval(), QStringLiteral("未按实际移除结果更新列表"));
    require(digest(QDir(movedPath).filePath(QStringLiteral("project.sqlite"))) == databaseDigest
        && digest(QDir(movedPath).filePath(QStringLiteral("media/generated/media.bin"))) == mediaDigest,
        QStringLiteral("移动时改写内容"));
}

void verifyRealTrash()
{
    // 仅移动本测试新建的小作品，真实系统调用在后台线程执行；不清空回收站。
    QTemporaryDir temporary;
    ProjectController controller;
    require(controller.setLibraryRoot(temporary.path()) && controller.createProject(QStringLiteral("SceneForge 回收站验收样本"), {}), controller.errorMessage());
    const auto path = controller.currentProjectPath();
    require(controller.closeProject() && controller.previewProjectRemoval(path) && controller.startProjectRemoval(), controller.errorMessage());
    waitUntil([&] { return !controller.projectRemovalBusy(); });
    require(controller.projectRemovalStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && !QFileInfo::exists(path) && controller.projects().isEmpty(), controller.errorMessage());
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ProjectRemovalTests"));
    if (application.arguments().size() == 4 && application.arguments()[1] == QStringLiteral("--expect-open-blocked")) {
        ProjectRepository repository;
        QString error;
        return repository.setLibraryRoot(application.arguments()[2], &error)
            && !repository.openProject(application.arguments()[3], nullptr, &error)
            && error.contains(QStringLiteral("打开或移除")) ? 0 : 2;
    }
    try {
        verifyRemoval();
        verifyRealTrash();
        std::cout << "Background removal, cancellation boundary, failure handling and real trash passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
