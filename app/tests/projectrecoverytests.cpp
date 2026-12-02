#include "../src/project/projectrepository.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& error) { if (!ok) throw std::runtime_error(error.toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
int crashChild(const QString& root)
{
    ProjectRepository repository;
    ProjectInfo info;
    ProjectDraft draft;
    QString error;
    require(repository.setLibraryRoot(root, &error) && repository.createProject("Crash test", {}, "series", &info, &error)
        && repository.loadDraft(&draft, &error), error);
    draft.episodes[0].scriptBlocks[0].text = QStringLiteral("已经提交的中文正文");
    draft.episodes[0].scriptText = draft.episodes[0].scriptBlocks[0].text;
    require(repository.saveDraft(draft, &error), error);
    auto db = QSqlDatabase::addDatabase("QSQLITE", "unfinished-transaction");
    db.setDatabaseName(QDir(info.path).filePath("project.sqlite"));
    require(db.open(), "child db");
    QSqlQuery query(db);
    require(query.exec("BEGIN IMMEDIATE") && query.exec("UPDATE script_blocks SET content='uncommitted destructive replacement'"), "child transaction");
    // 在真实未提交写事务期间由父测试终止本进程；仅使用临时作品，不影响用户资料库。
    std::cout << info.path.toStdString() << '\n' << "UNCOMMITTED_READY\n" << std::flush;
    return QCoreApplication::exec();
}
void verifyAbruptTermination()
{
    QTemporaryDir root;
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(), {"--crash-child", root.path()});
    require(child.waitForStarted(5000), "child start");
    QByteArray output;
    QElapsedTimer deadline; deadline.start();
    while (!output.contains("UNCOMMITTED_READY") && deadline.elapsed() < 15000 && child.state() != QProcess::NotRunning) {
        child.waitForReadyRead(100); output += child.readAllStandardOutput();
    }
    require(output.contains("UNCOMMITTED_READY"), QString::fromUtf8(output + child.readAllStandardError()));
    const auto path = QString::fromUtf8(output.split('\n').first()).trimmed();
    child.kill(); require(child.waitForFinished(5000), "child termination");
    ProjectRepository repository;
    ProjectInfo info;
    ProjectDraft draft;
    QString error;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &info, &error)
        && repository.loadDraft(&draft, &error), error);
    require(draft.episodes[0].scriptBlocks[0].text == QStringLiteral("已经提交的中文正文"), "uncommitted transaction escaped rollback");
    draft.episodes[0].scriptBlocks[0].text += QStringLiteral("，恢复后可继续保存");
    draft.episodes[0].scriptText = draft.episodes[0].scriptBlocks[0].text;
    require(repository.saveDraft(draft, &error), error);
    repository.closeProject();
    require(repository.openProject(path, &info, &error) && repository.loadDraft(&draft, &error)
        && draft.episodes[0].scriptText.endsWith(QStringLiteral("可继续保存")), error);
    repository.closeProject();
    std::cout << "Abrupt process termination: committed data preserved, unfinished transaction rolled back, lock recovered.\n";
}
void verifyBoundedLargeProject()
{
    QTemporaryDir root;
    ProjectRepository repository;
    ProjectInfo info;
    ProjectDraft draft;
    QString error;
    require(repository.setLibraryRoot(root.path(), &error) && repository.createProject("Large fixture", {}, "series", &info, &error), error);
    for (int e = 0; e < 60; ++e) {
        EpisodeDraft episode; episode.id = id(); episode.title = QStringLiteral("第 %1 集").arg(e + 1); episode.sortOrder = e;
        QStringList text;
        for (int s = 0; s < 10; ++s) {
            SceneDraft scene; scene.id = id(); scene.title = QStringLiteral("场次 %1").arg(s + 1); scene.sortOrder = s;
            episode.scenes.append(scene);
            ShotDraft shot; shot.id = id(); shot.sceneId = scene.id; shot.sortOrder = s;
            for (int b = 0; b < 8; ++b) {
                ScriptBlockDraft block; block.id = id(); block.sceneId = scene.id; block.sortOrder = s * 8 + b;
                block.blockType = "action"; block.text = QStringLiteral("人物走进房间，看见窗外的灯光。\n").repeated(20);
                text.append(block.text); episode.scriptBlocks.append(block); shot.scriptBlockIds.append(block.id);
            }
            episode.shots.append(shot);
            VisualReferenceDraft reference; reference.id = id(); reference.sceneId = scene.id; reference.shotIds = {shot.id};
            episode.visualReferences.append(reference);
        }
        episode.scriptText = text.join('\n'); draft.episodes.append(episode);
    }
    QElapsedTimer timer; timer.start();
    require(repository.saveDraft(draft, &error), error);
    const auto saveMs = timer.elapsed();
    require(QDir().mkpath(QDir(info.path).filePath("media/originals")), "media path");
    QFile media(QDir(info.path).filePath("media/originals/bounded-test.bin"));
    require(media.open(QIODevice::WriteOnly), "media open");
    const QByteArray chunk(1024 * 1024, 'x');
    for (int i = 0; i < 32; ++i) require(media.write(chunk) == chunk.size(), "media write");
    media.close();
    const auto package = root.filePath("large.sfpackage");
    timer.restart();
    require(ProjectPackageService::createPackage(info, package, true, &error), error);
    const auto packageMs = timer.elapsed();
    const auto restoreRoot = root.filePath("restore"); require(QDir().mkpath(restoreRoot), "restore root");
    ProjectInfo restored;
    timer.restart();
    require(ProjectPackageService::restorePackage(package, restoreRoot, &restored, &error), error);
    const auto restoreMs = timer.elapsed();
    repository.closeProject();
    require(repository.setLibraryRoot(restoreRoot, &error) && repository.openProject(restored.path, &restored, &error)
        && repository.loadDraft(&draft, &error), error);
    require(draft.episodes.size() == 60 && draft.episodes.last().scriptBlocks.size() == 80
        && draft.episodes.last().shots.size() == 10 && draft.episodes.last().visualReferences.size() == 10
        && QFileInfo(QDir(restored.path).filePath("media/originals/bounded-test.bin")).size() == 32 * 1024 * 1024, "large project roundtrip lost objects");
    repository.closeProject();
    std::cout << "60 episodes, 600 scenes/shots/references, 4800 paragraphs, 32 MiB media. Save=" << saveMs
        << "ms, package=" << packageMs << "ms, restore=" << restoreMs << "ms.\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        if (app.arguments().size() == 3 && app.arguments()[1] == "--crash-child") return crashChild(app.arguments()[2]);
        verifyAbruptTermination(); verifyBoundedLargeProject(); return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
