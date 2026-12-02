#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageinspection.h"
#include "../src/project/projectpackagejob.h"
#include "../src/documents/documentimportcontroller.h"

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
    require(condition(), QStringLiteral("后台范围检查未按时完成"));
}

void write(const QString& path, const QByteArray& data)
{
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

void verifyPreview()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("测试目录不可用"));
    const auto library = temporary.filePath(QStringLiteral("作品库"));
    const auto output = temporary.filePath(QStringLiteral("保存位置"));
    require(QDir().mkpath(output), QStringLiteral("保存位置不可用"));
    ProjectController controller;
    require(controller.setLibraryRoot(library) && controller.createProject(QStringLiteral("后台预览"), {}), controller.errorMessage());
    const auto sourcePath = controller.currentProjectPath();
    const auto original = temporary.filePath(QStringLiteral("原件.fountain"));
    write(original, QByteArray(".INT. ROOM - DAY\n\nA preview must not create a package.\n"));
    sceneforge::documents::DocumentImportController importer(&controller);
    require(importer.begin(QUrl::fromLocalFile(original)), importer.errorMessage());
    waitUntil([&] { return importer.state() != QStringLiteral("reading"); });
    require(importer.state() == QStringLiteral("review"), importer.errorMessage());
    importer.reviewModel()->reviewAll();
    importer.setAcknowledged(true);
    require(importer.confirm(), importer.errorMessage());
    const auto archivedOriginal = QDir(sourcePath).filePath(controller.documentImports().first().toMap()
        .value(QStringLiteral("relativePath")).toString());
    const auto originalDigest = digest(archivedOriginal);
    const auto mediaPath = QDir(sourcePath).filePath(QStringLiteral("media/generated/sample.bin"));
    write(mediaPath, QByteArray(4 * 1024 * 1024, 'x'));
    for (int i = 0; i < 8; ++i)
        write(QDir(sourcePath).filePath(QStringLiteral("media/generated/small-%1.bin").arg(i)), QByteArray(128 * 1024, 's'));
    const auto mediaDigest = digest(mediaPath);
    const auto begin = [&] {
        require(controller.startProjectPackagePreview(QUrl::fromLocalFile(output), {}), controller.errorMessage());
        require(controller.packagePreviewBusy() && controller.projectPackagePreview().isEmpty(),
            QStringLiteral("预览未后台执行或仍能确认旧结果"));
    };
    const auto settle = [&] { waitUntil([&] { return !controller.packagePreviewBusy(); }); };
    const auto noOutput = [&] {
        require(QDir(output).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty(),
            QStringLiteral("只读预览生成了输出文件"));
    };
    begin();
    require(!controller.startProjectPackagePreview(QUrl::fromLocalFile(output), {})
        && !controller.startProjectPackage() && !controller.confirmProjectPackage()
        && !controller.startPackageRestore() && !controller.closeProject()
        && !controller.renameProject(QStringLiteral("过期名称")) && !controller.setLibraryRoot(temporary.path()),
        QStringLiteral("检查期间接受了重入、写任务或上下文切换"));
    controller.cancelProjectPackagePreview();
    settle();
    require(controller.packagePreviewStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && controller.projectPackagePreview().isEmpty(), QStringLiteral("取消的预览重新出现"));
    noOutput();

    begin();
    require(controller.updateDraftField(QStringLiteral("theme"), QStringLiteral("保留检查期间的新想法")), controller.errorMessage());
    settle();
    require(controller.packagePreviewStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && controller.projectPackagePreview().isEmpty()
        && controller.briefTheme() == QStringLiteral("保留检查期间的新想法"), QStringLiteral("内容变化未取消旧预览或丢失用户修改"));

    begin();
    require(QDir().rmdir(output), QStringLiteral("无法移除测试空目录"));
    settle();
    require(controller.projectPackagePreview().isEmpty() && !controller.errorMessage().isEmpty()
        && controller.packagePreviewStatus().value(QStringLiteral("state")) == QStringLiteral("failed"),
        QStringLiteral("保存位置失效后仍能确认旧结果"));
    require(QDir().mkpath(output), QStringLiteral("无法重建测试保存位置"));

    int ticks = 0;
    QStringList phases;
    QTimer heartbeat;
    heartbeat.setInterval(0);
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; });
    const auto connection = QObject::connect(&controller, &ProjectController::packagePreviewChanged, [&] {
        phases.append(controller.packagePreviewStatus().value(QStringLiteral("phase")).toString());
    });
    heartbeat.start();
    begin();
    settle();
    heartbeat.stop();
    QObject::disconnect(connection);
    const auto preview = controller.projectPackagePreview();
    require(controller.packagePreviewStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && !preview.isEmpty() && ticks > 1 && phases.contains(QStringLiteral("扫描媒体目录"))
        && phases.contains(QStringLiteral("核验导入原件")) && phases.contains(QStringLiteral("检查媒体文件")),
        QStringLiteral("后台预览缺少结果、进度或没有释放事件循环"));
    require(preview.value(QStringLiteral("mediaCount")).toInt() == 10
        && preview.value(QStringLiteral("sources")).toList().first().toMap().value(QStringLiteral("status")) == QStringLiteral("included"),
        QStringLiteral("异步预览漏掉媒体或已核验原件"));
    noOutput();
    const auto databaseDigest = digest(QDir(sourcePath).filePath(QStringLiteral("project.sqlite")));
    ProjectRepository reader;
    QString error;
    require(reader.setLibraryRoot(library, &error), error);
    const auto project = reader.listProjects(nullptr).first();
    const auto inspected = inspectProjectPackage(project, {}, &error);
    require(inspected.value(QStringLiteral("token")) == preview.value(QStringLiteral("token"))
        && inspected.value(QStringLiteral("rows")) == preview.value(QStringLiteral("rows")),
        QStringLiteral("后台与同步范围检查不一致"));

    for (const auto& phase : {QStringLiteral("统计作品内容"), QStringLiteral("核验导入原件"),
        QStringLiteral("扫描媒体目录"), QStringLiteral("检查媒体文件"), QStringLiteral("汇总参考来源与范围")}) {
        bool cancelled = false;
        const auto result = inspectProjectPackage(project, {}, &error, [&] { return cancelled; },
            [&](const QString& current, int percent) {
                if (current == phase && (current != QStringLiteral("检查媒体文件") || percent > 0)) cancelled = true;
            });
        require(result.isEmpty() && cancelled, QStringLiteral("范围检查阶段未响应取消：") + phase);
    }

    // 工作线程已经返回，但界面尚未接收结果时，取消仍须丢弃本次预览。
    ProjectPackageJob delayedResult;
    require(delayedResult.start(PackagePreviewRequest{project, {}}), QStringLiteral("迟到结果测试未启动"));
    auto* thread = delayedResult.findChild<QThread*>();
    require(thread != nullptr, QStringLiteral("未建立后台检查线程"));
    bool cancelledAfterRead = false;
    QObject::connect(thread, &QThread::started, &delayedResult, [&] {
        thread->wait();
        cancelledAfterRead = delayedResult.cancel();
    }, Qt::QueuedConnection);
    waitUntil([&] { return !delayedResult.busy(); });
    require(cancelledAfterRead && delayedResult.status().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && delayedResult.preview().isEmpty(), QStringLiteral("迟到成功结果覆盖了取消操作"));

    write(archivedOriginal, QByteArray("invalid original"));
    begin();
    settle();
    require(controller.packagePreviewStatus().value(QStringLiteral("state")) == QStringLiteral("failed")
        && controller.projectPackagePreview().isEmpty() && controller.errorMessage().contains(QStringLiteral("无法核验")),
        QStringLiteral("损坏原件仍可确认带媒体打包"));
    QFile originalFile(original);
    require(originalFile.open(QIODevice::ReadOnly), QStringLiteral("原件不可读"));
    write(archivedOriginal, originalFile.readAll());
    begin();
    settle();
    require(!controller.projectPackagePreview().isEmpty(), controller.errorMessage());
    noOutput();
    require(digest(QDir(sourcePath).filePath(QStringLiteral("project.sqlite"))) == databaseDigest
        && digest(archivedOriginal) == originalDigest && digest(mediaPath) == mediaDigest,
        QStringLiteral("预览更改了作品、原件或媒体"));
    const auto package = controller.projectPackagePreview().value(QStringLiteral("targetPath")).toString();
    require(controller.startProjectPackage(), controller.errorMessage());
    waitUntil([&] { return !controller.packageCreateBusy(); });
    require(controller.packageCreateStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && QFileInfo::exists(QDir(package).filePath(QStringLiteral("manifest.json"))),
        QStringLiteral("新预览不能经确认后创建资料包"));
    require(controller.closeProject(), controller.errorMessage());
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ProjectPackagePreviewTests"));
    try {
        verifyPreview();
        std::cout << "Background package preview, cancellation and stale results passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
