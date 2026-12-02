#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackagejob.h"
#include "../src/project/projectpackagemanifest.h"
#include "../src/project/projectpackagerestorepreview.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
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
    require(condition(), QStringLiteral("恢复预览任务未按时结束（%1 ms）").arg(timer.elapsed()), where);
}
QByteArray read(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), QStringLiteral("测试文件不可读"));
    return file.readAll();
}
void write(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), QStringLiteral("测试文件写入失败"));
}
QByteArray digest(const QString& path)
{
    return QCryptographicHash::hash(read(path), QCryptographicHash::Sha256);
}
void verifyPreview()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("测试目录不可用"));
    const auto library = temporary.filePath(QStringLiteral("原资料库"));
    const auto destination = temporary.filePath(QStringLiteral("恢复位置"));
    require(QDir().mkpath(destination), QStringLiteral("恢复位置创建失败"));
    ProjectController controller;
    require(controller.setLibraryRoot(library) && controller.createProject(QStringLiteral("原稿"), {}), controller.errorMessage());
    const auto source = controller.currentProjectPath();
    const auto sourceId = controller.currentProjectId();
    const auto media = QDir(source).filePath(QStringLiteral("media/generated/test.bin"));
    write(media, QByteArray(4 * 1024 * 1024, 'm'));
    require(controller.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("恢复预览不能改写的原稿")), controller.errorMessage());
    require(controller.previewProjectPackage(QUrl::fromLocalFile(temporary.path()), {}), controller.errorMessage());
    const auto package = controller.projectPackagePreview().value(QStringLiteral("targetPath")).toString();
    require(controller.confirmProjectPackage(), controller.errorMessage());
    const auto packageUrl = QUrl::fromLocalFile(package);
    const auto targetUrl = QUrl::fromLocalFile(destination);
    require(!controller.startPackageRestorePreview(packageUrl, targetUrl, {}), QStringLiteral("打开作品时仍可预览恢复"));
    require(controller.closeProject(), controller.errorMessage());
    const auto manifestPath = QDir(package).filePath(QStringLiteral("manifest.json"));
    const auto originalManifest = read(manifestPath);
    const auto originalDatabase = digest(QDir(source).filePath(QStringLiteral("project.sqlite")));
    const auto packageDatabase = digest(QDir(package).filePath(QStringLiteral("project.sqlite")));
    const auto originalMedia = digest(media);
    // 大清单包含尚未核验的文件声明，预览只检查清单，不应声称这些文件已通过完整性校验。
    auto object = QJsonDocument::fromJson(originalManifest).object();
    auto files = object.value(QStringLiteral("files")).toArray();
    for (int index = 0; index < 14000; ++index) {
        files.append(QJsonObject{{QStringLiteral("path"), QStringLiteral("media/generated/declared-%1.bin").arg(index)},
            {QStringLiteral("size"), 1}, {QStringLiteral("sha256"), QString(64, QLatin1Char('a'))}});
    }
    object.insert(QStringLiteral("files"), files);
    object.insert(QStringLiteral("sourceDocuments"), QJsonArray{
        QJsonObject{{QStringLiteral("status"), QStringLiteral("missing")}, {QStringLiteral("sourceName"), QStringLiteral("缺失原稿")}},
        QJsonObject{{QStringLiteral("status"), QStringLiteral("omitted_media")}, {QStringLiteral("sourceName"), QStringLiteral("排除原稿")}}});
    const auto largeManifest = QJsonDocument(object).toJson(QJsonDocument::Compact);
    require(largeManifest.size() > 1024 * 1024, QStringLiteral("没有覆盖多块读取"));
    write(manifestPath, largeManifest);
    const auto noOutput = [&] {
        require(QDir(destination).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty()
            && controller.libraryRoot() == library && controller.projects().size() == 1,
            QStringLiteral("预览创建了输出或改变资料库"));
    };
    const auto begin = [&] {
        require(controller.startPackageRestorePreview(packageUrl, targetUrl, QStringLiteral(" 指定副本 ")), controller.errorMessage());
        require(controller.packageRestorePreviewBusy() && controller.packageRestorePreview().isEmpty(),
            QStringLiteral("检查未后台执行或保留旧确认"));
    };
    const auto settle = [&] { waitUntil([&] { return !controller.packageRestorePreviewBusy(); }); };
    QString error;
    for (const auto& wanted : {QStringLiteral("检查恢复位置"), QStringLiteral("读取资料包清单"),
        QStringLiteral("解析资料包清单"), QStringLiteral("校验清单结构"), QStringLiteral("校验清单文件记录"),
        QStringLiteral("汇总恢复范围与缺失项"), QStringLiteral("恢复预览检查完成")}) {
        bool cancelled = false;
        ProjectPackageControl control;
        control.cancelled = [&] { return cancelled; };
        control.progress = [&](const QString& phase, int percent) {
            if (phase == wanted && (phase != QStringLiteral("读取资料包清单") || (percent > 0 && percent < 100))
                && (phase != QStringLiteral("校验清单文件记录") || percent > 0)) cancelled = true;
        };
        require(inspectPackageRestore(package, destination, {}, &error, &control).isEmpty()
            && cancelled && error.contains(QStringLiteral("已取消")), wanted + error);
        noOutput();
    }
    begin();
    require(!controller.startPackageRestorePreview(packageUrl, targetUrl, {})
        && !controller.previewPackageRestore(packageUrl, targetUrl, {}) && !controller.confirmPackageRestore()
        && !controller.startPackageRestore() && !controller.startProjectPackage()
        && !controller.openProject(source) && !controller.setLibraryRoot(destination)
        && !controller.startRemovalPreview(source) && !controller.duplicateProject(source),
        QStringLiteral("预览期间接受了重入、恢复或资料库修改"));
    controller.cancelPackageRestorePreview();
    settle();
    require(controller.packageRestorePreviewStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && controller.packageRestorePreview().isEmpty(), QStringLiteral("取消后旧结果重新出现"));
    noOutput();

    int ticks = 0;
    QStringList phases;
    QTimer heartbeat;
    heartbeat.setInterval(0);
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; });
    QObject::connect(&controller, &ProjectController::packageRestorePreviewTaskChanged, [&] {
        phases.append(controller.packageRestorePreviewStatus().value(QStringLiteral("phase")).toString());
    });
    heartbeat.start();
    begin();
    settle();
    heartbeat.stop();
    auto preview = controller.packageRestorePreview();
    require(ticks > 1 && phases.contains(QStringLiteral("读取资料包清单"))
        && phases.contains(QStringLiteral("校验清单文件记录")) && phases.contains(QStringLiteral("汇总恢复范围与缺失项"))
        && preview.value(QStringLiteral("fileCount")).toInt() == files.size()
        && preview.value(QStringLiteral("projectName")) == QStringLiteral("指定副本")
        && preview.value(QStringLiteral("warnings")).toStringList().size() == 2,
        QStringLiteral("预览没有正确汇总、报告进度或释放事件循环：") + controller.errorMessage());
    require(preview.value(QStringLiteral("token")).toString() == QString::fromLatin1(
        QCryptographicHash::hash(largeManifest, QCryptographicHash::Sha256).toHex()), QStringLiteral("分块读取摘要不一致"));
    auto expected = inspectPackageRestore(package, destination, QStringLiteral("指定副本"), &error);
    for (const auto& key : {QStringLiteral("projectId"), QStringLiteral("targetPath")}) { preview.remove(key); expected.remove(key); }
    require(preview == expected && read(manifestPath) == largeManifest, QStringLiteral("同步/后台预览不同或修改了源清单"));
    noOutput();
    // 大清单中声明但不存在的文件，只能在人工确认后的实际恢复中判为失败。
    require(controller.startPackageRestore(), controller.errorMessage());
    waitUntil([&] { return !controller.packageRestoreBusy(); });
    require(controller.packageRestoreStatus().value(QStringLiteral("state")) == QStringLiteral("failed"), QStringLiteral("未校验实际文件就恢复成功"));
    noOutput();

    ProjectPackageJob late;
    require(late.start(PackageRestorePreviewRequest{package, destination, {}}), QStringLiteral("迟到结果测试未启动"));
    auto* thread = late.findChild<QThread*>();
    bool cancelledAfterRead = false;
    QObject::connect(thread, &QThread::started, &late, [&] { thread->wait(); cancelledAfterRead = late.cancel(); }, Qt::QueuedConnection);
    waitUntil([&] { return !late.busy(); });
    require(cancelledAfterRead && late.preview().isEmpty()
        && late.status().value(QStringLiteral("state")) == QStringLiteral("cancelled"), QStringLiteral("迟到的预览覆盖了取消"));

    begin();
    auto* controllerThread = controller.findChildren<QThread*>().last();
    bool removed = false;
    QObject::connect(controllerThread, &QThread::started, &controller, [&] { controllerThread->wait(); removed = QDir().rmdir(destination); }, Qt::QueuedConnection);
    settle();
    require(removed && controller.packageRestorePreview().isEmpty()
        && controller.packageRestorePreviewStatus().value(QStringLiteral("state")) == QStringLiteral("failed"), QStringLiteral("接受了已失效的目标目录"));
    require(QDir().mkpath(destination), QStringLiteral("测试目录未能恢复"));
    write(manifestPath, QByteArray("invalid JSON"));
    begin();
    settle();
    require(controller.packageRestorePreviewStatus().value(QStringLiteral("state")) == QStringLiteral("failed")
        && controller.packageRestorePreview().isEmpty() && !controller.errorMessage().isEmpty(), QStringLiteral("无效清单仍可确认"));
    QFile oversized(manifestPath);
    require(oversized.open(QIODevice::WriteOnly) && oversized.resize(kMaximumPackageManifestBytes + 1), QStringLiteral("超限样本创建失败"));
    oversized.close();
    ProjectPackageManifest inspected;
    require(!readProjectPackageManifest(package, &inspected, &error) && error.contains(QStringLiteral("64 MiB")), error);
    write(manifestPath, originalManifest);
    begin();
    settle();
    require(!controller.packageRestorePreview().isEmpty(), controller.errorMessage());
    // 清单在预览后变化时，执行阶段拒绝旧摘要。
    write(manifestPath, originalManifest + QByteArray(" "));
    require(controller.startPackageRestore(), controller.errorMessage());
    waitUntil([&] { return !controller.packageRestoreBusy(); });
    require(controller.packageRestoreStatus().value(QStringLiteral("state")) == QStringLiteral("failed"), QStringLiteral("接受了变化后的旧清单确认"));
    noOutput();
    write(manifestPath, originalManifest);
    begin();
    settle();
    const auto restoredPath = controller.packageRestorePreview().value(QStringLiteral("targetPath")).toString();
    require(controller.startPackageRestore(), controller.errorMessage());
    waitUntil([&] { return !controller.packageRestoreBusy(); });
    require(controller.packageRestoreStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && controller.libraryRoot() == destination && controller.openProject(restoredPath)
        && controller.currentProjectId() != sourceId && controller.currentProjectName() == QStringLiteral("指定副本")
        && controller.scriptText() == QStringLiteral("恢复预览不能改写的原稿"), controller.errorMessage());
    require(digest(QDir(restoredPath).filePath(QStringLiteral("media/generated/test.bin"))) == originalMedia
        && digest(QDir(source).filePath(QStringLiteral("project.sqlite"))) == originalDatabase
        && digest(QDir(package).filePath(QStringLiteral("project.sqlite"))) == packageDatabase
        && digest(media) == originalMedia && read(manifestPath) == originalManifest, QStringLiteral("预览/恢复改变了源内容或副本媒体不完整"));
    require(controller.closeProject(), controller.errorMessage());
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ProjectPackageRestorePreviewTests"));
    try {
        verifyPreview();
        std::cout << "Background restore preview, cancellation and confirmed recovery passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
