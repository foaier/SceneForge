#include "../src/project/projectcontroller.h"
#include "../src/project/projectlifecycleservice.h"
#include "../src/project/projectpackagecontrol.h"
#include "../src/project/projectpackageservice.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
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
    require(condition(), QStringLiteral("后台备份未按时完成（已等待 %1 ms）").arg(timer.elapsed()), where);
}
void write(const QString& path, const QByteArray& bytes)
{
    require(QDir().mkpath(QFileInfo(path).absolutePath()), QStringLiteral("测试目录创建失败"));
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), QStringLiteral("测试文件写入失败"));
}
QByteArray digest(const QString& path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(file.open(QIODevice::ReadOnly) && hash.addData(&file), QStringLiteral("测试文件读取失败"));
    return hash.result();
}
void verifyBackup()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("测试临时目录不可用"));
    const auto library = temporary.filePath(QStringLiteral("作品库"));
    const auto output = temporary.filePath(QStringLiteral("备份位置"));
    require(QDir().mkpath(output), QStringLiteral("输出目录不可用"));
    ProjectController controller;
    require(controller.setLibraryRoot(library) && controller.createProject(QStringLiteral("完整备份"), {}), controller.errorMessage());
    require(controller.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("必须恢复的剧本")), controller.errorMessage());
    const auto source = controller.currentProjectPath();
    const auto sourceId = controller.currentProjectId();
    const auto media = QDir(source).filePath(QStringLiteral("media/generated/media.bin"));
    const auto persistent = QDir(source).filePath(QStringLiteral("exports/交付文件.bin"));
    const auto note = QDir(source).filePath(QStringLiteral("notes.txt"));
    write(media, QByteArray(4 * 1024 * 1024, 'm'));
    write(persistent, QByteArray(2 * 1024 * 1024, 'e'));
    write(note, QByteArray("keep notes"));
    write(QDir(source).filePath(QStringLiteral("temp/ignore.bin")), QByteArray("cache"));
    write(QDir(source).filePath(QStringLiteral("thumbnails/ignore.bin")), QByteArray("thumbnail"));
    controller.retrySave();
    waitUntil([&] { return controller.saveStatus() == QStringLiteral("saved"); });
    require(controller.closeProject(), controller.errorMessage());
    const auto sourceDigest = digest(QDir(source).filePath(QStringLiteral("project.sqlite")));
    const auto mediaDigest = digest(media);
    const auto persistentDigest = digest(persistent);
    const auto preview = [&] {
        require(controller.previewProjectRemoval(source), controller.errorMessage());
        return controller.projectRemovalPreview();
    };
    const auto noOutput = [&] {
        require(QDir(output).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty(),
            QStringLiteral("取消或失败后留下资料包或临时文件"));
        require(QFileInfo::exists(source), QStringLiteral("备份操作移除了源作品"));
    };
    const auto noTemporary = [&] {
        require(QDir(output).entryList({QStringLiteral("*.partial-*")}, QDir::Dirs | QDir::Hidden).isEmpty(),
            QStringLiteral("备份留下临时目录"));
    };
    QString error;
    QString package;
    // 独立测试每个可取消阶段；持久文件阶段经过实际分块读写后再取消。
    for (const auto& wanted : {QStringLiteral("核对移除范围"), QStringLiteral("生成作品快照"),
        QStringLiteral("复制并校验持久文件"), QStringLiteral("核验来源与打包范围"),
        QStringLiteral("写入资料包清单"), QStringLiteral("复核移除范围")}) {
        bool cancelled = false;
        int blocks = 0;
        ProjectPackageControl control;
        control.cancelled = [&] { return cancelled; };
        control.progress = [&](const QString& phase, int) {
            if (phase == wanted && (phase != QStringLiteral("复制并校验持久文件") || ++blocks > 2)) cancelled = true;
        };
        const auto scope = preview();
        const bool succeeded = ProjectLifecycleService::backupBeforeRemoval(library, scope, output, &package, &error, &control);
        require(!succeeded && cancelled && error == QStringLiteral("资料包创建已取消。") && package.isEmpty(), wanted + QStringLiteral(": ") + error);
        noOutput();
    }
    auto scope = preview();
    bool mutated = false;
    ProjectPackageControl changed;
    changed.progress = [&](const QString& phase, int) {
        if (!mutated && phase == QStringLiteral("写入资料包清单")) {
            write(note, QByteArray("changed after copy"));
            mutated = true;
        }
    };
    require(!ProjectLifecycleService::backupBeforeRemoval(library, scope, output, &package, &error, &changed)
        && mutated && error.contains(QStringLiteral("范围已变化")), QStringLiteral("发布前未复核媒体之外的持久文件：") + error);
    noOutput();
    write(note, QByteArray("keep notes"));

    preview();
    require(controller.startRemovalBackup(QUrl::fromLocalFile(output)) && controller.removalBackupBusy(), controller.errorMessage());
    require(!controller.confirmProjectRemoval() && !controller.openProject(source)
        && !controller.startRemovalBackup(QUrl::fromLocalFile(output)) && !controller.backupProjectBeforeRemoval(output)
        && !controller.setLibraryRoot(temporary.path()) && !controller.previewProjectRemoval(source)
        && !controller.startPackageRestore() && !controller.startProjectPackage(), QStringLiteral("备份期间允许删除、重入或切换上下文"));
    require(controller.cancelRemovalBackup() && !controller.cancelRemovalBackup(), QStringLiteral("取消被重复接受"));
    waitUntil([&] { return !controller.removalBackupBusy(); });
    require(controller.removalBackupStatus().value(QStringLiteral("state")) == QStringLiteral("cancelled")
        && !controller.confirmProjectRemoval(), QStringLiteral("备份取消后不经重新核对就允许移除"));
    noOutput();

    preview();
    require(controller.startRemovalBackup(QUrl::fromLocalFile(output)), controller.errorMessage());
    controller.cancelProjectRemoval();
    waitUntil([&] { return !controller.removalBackupBusy(); });
    require(controller.projectRemovalPreview().isEmpty() && !controller.confirmProjectRemoval(),
        QStringLiteral("关闭后的旧移除预览重新出现"));
    noOutput();

    preview();
    write(note, QByteArray("changed before backup"));
    require(controller.startRemovalBackup(QUrl::fromLocalFile(output)), controller.errorMessage());
    waitUntil([&] { return !controller.removalBackupBusy(); });
    require(controller.removalBackupStatus().value(QStringLiteral("state")) == QStringLiteral("failed")
        && !controller.confirmProjectRemoval(), QStringLiteral("范围变化后备份仍成功或允许移除"));
    noOutput();
    write(note, QByteArray("keep notes"));
    preview();
    require(!controller.startRemovalBackup(QUrl::fromLocalFile(source)) && !controller.confirmProjectRemoval(),
        QStringLiteral("接受源作品内的备份位置或失效备份后仍能移除"));
    noOutput();

    preview();
    int ticks = 0;
    QStringList phases;
    QTimer heartbeat;
    heartbeat.setInterval(0);
    QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++ticks; });
    const auto connection = QObject::connect(&controller, &ProjectController::removalBackupChanged, [&] {
        phases.append(controller.removalBackupStatus().value(QStringLiteral("phase")).toString());
    });
    heartbeat.start();
    require(controller.startRemovalBackup(QUrl::fromLocalFile(output)), controller.errorMessage());
    waitUntil([&] { return !controller.removalBackupBusy(); });
    heartbeat.stop();
    QObject::disconnect(connection);
    require(controller.removalBackupStatus().value(QStringLiteral("state")) == QStringLiteral("completed")
        && ticks > 1 && phases.contains(QStringLiteral("复制并校验持久文件")) && phases.contains(QStringLiteral("复核移除范围")),
        QStringLiteral("备份缺少阶段进度、阻塞事件或失败：") + controller.errorMessage());
    package = controller.projectRemovalPreview().value(QStringLiteral("backupPath")).toString();
    require(!package.isEmpty() && !controller.projectRemovalPreview().value(QStringLiteral("backupNeedsReview")).toBool()
        && QFileInfo::exists(source) && controller.projects().size() == 1, QStringLiteral("备份成功后自动移除了源作品"));
    noTemporary();
    require(digest(QDir(source).filePath(QStringLiteral("project.sqlite"))) == sourceDigest
        && digest(media) == mediaDigest && digest(persistent) == persistentDigest,
        QStringLiteral("备份修改了源作品或媒体"));
    require(digest(QDir(package).filePath(QStringLiteral("exports/交付文件.bin"))) == persistentDigest
        && !QFileInfo::exists(QDir(package).filePath(QStringLiteral("temp/ignore.bin")))
        && !QFileInfo::exists(QDir(package).filePath(QStringLiteral("thumbnails/ignore.bin"))),
        QStringLiteral("完整备份漏掉持久文件或包含缓存"));
    // 备份成功后仍重新校验实际移除范围，不把成功备份当作删除授权。
    write(note, QByteArray("changed after backup"));
    require(!controller.confirmProjectRemoval() && QFileInfo::exists(source), QStringLiteral("备份后的新内容被旧确认移除"));
    controller.cancelProjectRemoval();
    const auto restoreRoot = temporary.filePath(QStringLiteral("恢复验证"));
    require(QDir().mkpath(restoreRoot), QStringLiteral("恢复目录不可用"));
    ProjectInfo restored;
    require(ProjectPackageService::restorePackage(package, restoreRoot, &restored, &error), error);
    require(restored.id != sourceId && digest(QDir(restored.path).filePath(QStringLiteral("media/generated/media.bin"))) == mediaDigest
        && digest(QDir(restored.path).filePath(QStringLiteral("exports/交付文件.bin"))) == persistentDigest,
        QStringLiteral("备份不能独立恢复完整媒体和持久文件"));
    require(controller.setLibraryRoot(restoreRoot) && controller.openProject(restored.path)
        && controller.scriptText() == QStringLiteral("必须恢复的剧本"), controller.errorMessage());
    require(controller.closeProject(), controller.errorMessage());
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("RemovalBackupTests"));
    try {
        verifyBackup();
        std::cout << "Background full backup, cancellation and source protection passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
