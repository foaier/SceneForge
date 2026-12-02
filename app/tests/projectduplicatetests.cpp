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
#include <QSemaphore>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <atomic>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;

namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}
void waitUntil(const std::function<bool()>& condition,
               const std::source_location location = std::source_location::current())
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 10000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(condition(), QStringLiteral("后台复制等待超时，测试行 %1，已等待 %2 毫秒")
        .arg(location.line()).arg(timer.elapsed()));
}
void writeFile(const QString& path, const QByteArray& bytes)
{
    require(QDir().mkpath(QFileInfo(path).absolutePath()), QStringLiteral("无法创建样例目录"));
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), QStringLiteral("样例不可写"));
}
QByteArray digest(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(file.open(QIODevice::ReadOnly) && hash.addData(&file), QStringLiteral("样例不可读"));
    return hash.result();
}

void verifyDuplication()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("测试目录不可用"));
    ProjectController controller;
    const auto library = temporary.filePath(QStringLiteral("资料库"));
    require(controller.setLibraryRoot(library) && controller.createProject(QStringLiteral("复制来源"), QStringLiteral("作品简报")), controller.errorMessage());
    const auto sourcePath = controller.currentProjectPath();
    const auto sourceId = controller.currentProjectId();
    require(!controller.startProjectDuplicate(sourcePath), QStringLiteral("未关闭作品仍允许复制"));
    require(controller.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("完整保留的正文")), controller.errorMessage());
    controller.retrySave();
    waitUntil([&] { return controller.saveStatus() == QStringLiteral("saved"); });
    require(controller.closeProject() && controller.setProjectArchived(sourcePath, true), controller.errorMessage());
    const auto media = QDir(sourcePath).filePath(QStringLiteral("media/generated/sample.bin"));
    const auto notes = QDir(sourcePath).filePath(QStringLiteral("exports/notes.bin"));
    const auto cache = QDir(sourcePath).filePath(QStringLiteral("temp/skip.bin"));
    writeFile(media, QByteArray(4 * 1024 * 1024, 'm'));
    writeFile(notes, QByteArray(2 * 1024 * 1024, 'n'));
    writeFile(cache, QByteArray(100, 'c'));
    const auto databaseDigest = digest(QDir(sourcePath).filePath(QStringLiteral("project.sqlite")));
    const auto mediaDigest = digest(media);
    const auto notesDigest = digest(notes);
    QString error;
    ProjectRepository reader;
    require(reader.setLibraryRoot(library, &error), error);
    const auto scratchDirectories = [] {
        return QDir(QDir::tempPath()).entryList({QStringLiteral("ProjectDuplicateTests-*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    };
    const auto initialScratch = scratchDirectories();
    const auto verifyUnchanged = [&] {
        require(digest(QDir(sourcePath).filePath(QStringLiteral("project.sqlite"))) == databaseDigest
            && digest(media) == mediaDigest && digest(notes) == notesDigest, QStringLiteral("复制改动了源作品"));
        require(QDir(library).entryList({QStringLiteral(".restore-*"), QStringLiteral(".sceneforge-access-*")},
            QDir::Dirs | QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty(), QStringLiteral("残留临时副本或访问锁"));
        require(scratchDirectories() == initialScratch, QStringLiteral("残留复制临时资料"));
    };

    // 文件复制已发生后取消，以及中间包完成后取消，都不能留下可见副本。
    const QStringList phases{
        QStringLiteral("打开待复制作品"), QStringLiteral("扫描复制范围"), QStringLiteral("核验复制文件"),
        QStringLiteral("核验复制数据库"), QStringLiteral("准备副本 · 生成作品快照"),
        QStringLiteral("准备副本 · 复制并校验持久文件"), QStringLiteral("准备副本 · 核验来源与打包范围"),
        QStringLiteral("准备副本 · 写入资料包清单"), QStringLiteral("复核复制范围"),
        QStringLiteral("准备副本 · 完成临时资料"), QStringLiteral("生成副本 · 校验资料包文件"),
        QStringLiteral("生成副本 · 复制资料包文件"), QStringLiteral("生成副本 · 核验复制后的文件"),
        QStringLiteral("生成副本 · 核对来源记录与作品数据")};
    for (const auto& selectedPhase : phases) {
        bool cancelled = false;
        ProjectPackageControl control;
        control.cancelled = [&] { return cancelled; };
        control.progress = [&](const QString& phase, int percent) {
            if (phase == selectedPhase && (!phase.contains(QStringLiteral("复制资料包文件")) || percent > 0)) cancelled = true;
        };
        ProjectInfo copy;
        require(!ProjectLifecycleService::duplicateProject(library, sourcePath, &copy, &error, &control)
            && cancelled && error == QStringLiteral("作品复制已取消。") && copy.path.isEmpty(), selectedPhase + QStringLiteral(": ") + error);
        require(reader.listProjects(nullptr).size() == 1, QStringLiteral("取消后出现可见副本"));
        verifyUnchanged();
    }
    int publications = 0;
    ProjectPackageControl rejectPublish;
    rejectPublish.beginPublish = [&] { ++publications; return false; };
    require(!ProjectLifecycleService::duplicateProject(library, sourcePath, nullptr, &error, &rejectPublish)
        && publications == 1 && error == QStringLiteral("作品复制已取消。"), QStringLiteral("最终发布前拒绝未生效"));
    verifyUnchanged();

    bool changed = false;
    const auto extra = QDir(sourcePath).filePath(QStringLiteral("exports/late.txt"));
    ProjectPackageControl changeRange;
    changeRange.progress = [&](const QString& phase, int) {
        if (phase == QStringLiteral("复核复制范围")) { writeFile(extra, "changed"); changed = true; }
    };
    require(!ProjectLifecycleService::duplicateProject(library, sourcePath, nullptr, &error, &changeRange)
        && changed && error.contains(QStringLiteral("变化")), QStringLiteral("未发现复制时持久文件范围变化"));
    require(QFile::remove(extra), QStringLiteral("无法清理变化样本"));
    verifyUnchanged();

    // 用受控线程停在最终边界，证明发布时副本尚不可见且源作品仍被锁定。
    QSemaphore atBoundary, releaseBoundary;
    std::atomic<bool> published{false};
    ProjectInfo committedCopy;
    QString workerError;
    bool committed = false;
    auto* thread = QThread::create([&] {
        ProjectPackageControl control;
        control.cancelled = [&] { return published.load(); };
        control.beginPublish = [&] { atBoundary.release(); releaseBoundary.acquire(); return true; };
        control.progress = [&](const QString& phase, int) {
            if (phase == QStringLiteral("正在完成复制，暂不可取消")) published = true;
        };
        committed = ProjectLifecycleService::duplicateProject(library, sourcePath, &committedCopy, &workerError, &control);
    });
    thread->start();
    const bool entered = atBoundary.tryAcquire(1, 10000);
    const bool hidden = reader.listProjects(nullptr).size() == 1;
    const bool locked = !reader.openProject(sourcePath, nullptr, &error);
    releaseBoundary.release();
    thread->wait();
    delete thread;
    require(entered && hidden && locked && committed && published, workerError);
    require(committedCopy.id != sourceId && committedCopy.path != sourcePath && !committedCopy.archived,
        QStringLiteral("副本身份或归档状态未独立"));
    require(reader.openProject(committedCopy.path, nullptr, &error) && !reader.currentProject().archived, error);
    ProjectDraft copiedDraft;
    require(reader.loadDraft(&copiedDraft, &error), error);
    reader.closeProject();
    require(digest(QDir(committedCopy.path).filePath(QStringLiteral("media/generated/sample.bin"))) == mediaDigest
        && digest(QDir(committedCopy.path).filePath(QStringLiteral("exports/notes.bin"))) == notesDigest
        && !QFileInfo::exists(QDir(committedCopy.path).filePath(QStringLiteral("temp/skip.bin"))), QStringLiteral("副本持久文件或缓存边界错误"));
    verifyUnchanged();

    require(controller.startProjectDuplicate(sourcePath) && controller.projectDuplicateBusy(), controller.errorMessage());
    require(!controller.startProjectDuplicate(sourcePath) && !controller.setLibraryRoot(temporary.path())
        && !controller.openProject(sourcePath) && !controller.duplicateProject(sourcePath)
        && !controller.startRemovalPreview(sourcePath) && !controller.setProjectArchived(sourcePath, false)
        && !controller.startPackageRestorePreview(QUrl::fromLocalFile(temporary.path()), QUrl::fromLocalFile(library), {}),
        QStringLiteral("复制运行时未阻止冲突操作"));
    require(controller.cancelProjectDuplicate(), QStringLiteral("取消请求被拒绝"));
    waitUntil([&] { return !controller.projectDuplicateBusy(); });
    require(controller.projectDuplicateStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled"), controller.errorMessage());
    verifyUnchanged();

    require(reader.openProject(sourcePath, nullptr, &error), error);
    require(controller.startProjectDuplicate(sourcePath), controller.errorMessage());
    waitUntil([&] { return !controller.projectDuplicateBusy(); });
    require(controller.projectDuplicateStatus().value(QStringLiteral("state")) == QStringLiteral("failed"), QStringLiteral("已占用作品复制未失败"));
    reader.closeProject();

    int ticks = 0;
    QSet<QString> reported;
    QTimer heartbeat;
    heartbeat.setInterval(0);
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { if (controller.projectDuplicateBusy()) ++ticks; });
    QObject::connect(&controller, &ProjectController::projectDuplicateChanged, [&] {
        reported.insert(controller.projectDuplicateStatus().value(QStringLiteral("phase")).toString());
    });
    heartbeat.start();
    require(controller.startProjectDuplicate(sourcePath), controller.errorMessage());
    waitUntil([&] { return !controller.projectDuplicateBusy(); });
    heartbeat.stop();
    require(controller.projectDuplicateStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && ticks > 0 && reported.size() > 5 && controller.projects().size() == 3 && !controller.hasOpenProject()
        && controller.libraryRoot() == library, controller.errorMessage());
    verifyUnchanged();
    require(controller.openProject(committedCopy.path) && controller.scriptText() == QStringLiteral("完整保留的正文")
        && controller.briefDescription() == QStringLiteral("作品简报"), controller.errorMessage());
    require(controller.closeProject(), controller.errorMessage());

    // 任务析构必须等待后台取消完成，不遗留仍持有作品锁的线程。
    {
        ProjectPackageJob job;
        require(job.start(ProjectDuplicateRequest{library, sourcePath}), QStringLiteral("无法启动析构用例"));
        QCoreApplication::processEvents();
    }
    require(reader.openProject(sourcePath, nullptr, &error), error);
    reader.closeProject();
    verifyUnchanged();
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ProjectDuplicateTests"));
    try {
        verifyDuplication();
        std::cout << "Background project duplication, cancellation, publication and source preservation passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
