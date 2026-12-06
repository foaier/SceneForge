#include "../src/documents/documentexportcontroller.h"
#include "../src/documents/exportfilepublisher.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/scriptexportbuilder.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <iostream>
#include <stdexcept>

using sceneforge::documents::DocumentExportController;
using sceneforge::project::ProjectController;
namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}
void waitUntil(const std::function<bool()>& predicate)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < 20000) {
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(predicate(), QStringLiteral("等待导出状态超时。"));
}
QByteArray read(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), QStringLiteral("无法读取验证文件。"));
    return file.readAll();
}
void write(const QString& path, const QByteArray& data)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), QStringLiteral("无法写入验证文件。"));
}
QString readOutput(const QString& path, const QString& format)
{
    QTemporaryDir temporary;
    const auto report = temporary.filePath(QStringLiteral("read.json"));
    QProcess process;
    process.start(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("SceneForgeDocumentWorker.exe")),
        {format, path, report});
    require(process.waitForFinished(15000) && process.exitCode() == 0, QStringLiteral("无法验证输出文字。"));
    const auto object = QJsonDocument::fromJson(read(report)).object();
    require(object.value("error").toString().isEmpty(), object.value("error").toString());
    QStringList lines;
    for (const auto& row : object.value("blocks").toArray()) lines.append(row.toObject().value("text").toString());
    return lines.join(QLatin1Char('\n'));
}
QVariantMap options(const QString& episode, const QString& version = QStringLiteral("current"))
{
    return {{"format", "docx"}, {"template", "short_drama"}, {"scope", "episode"}, {"episodeId", episode},
        {"versionIds", QVariantMap{{episode, version}}}, {"author", "Author"}, {"notes", "PRIVATE_NOTE_SENTINEL"},
        {"edition", "PRIVATE_EDITION_SENTINEL"}, {"includeNotes", false}, {"includeVersionInfo", false}};
}

void verifySelectionRules()
{
    using namespace sceneforge::project;
    ProjectDraft draft;
    EpisodeDraft first;
    first.id = QStringLiteral("one");
    first.title = QStringLiteral("第一集");
    first.scriptBlocks = {{"original", {}, "action", "ORIGINAL_SENTINEL"}};
    ScriptVersionDraft translation;
    translation.id = QStringLiteral("english");
    translation.language = QStringLiteral("English");
    translation.versionType = QStringLiteral("translation");
    translation.blocks = {{"heading", {}, "scene_heading", "INT. ROOM - NIGHT"}, {"dialogue", {}, "dialogue", "TRANSLATED_SENTINEL"}};
    first.scriptVersions.append(translation);
    EpisodeDraft second;
    second.id = QStringLiteral("two");
    second.title = QStringLiteral("第二集");
    second.scriptBlocks = {{"second", {}, "action", "SECOND_EPISODE_SENTINEL"}};
    draft.episodes = {first, second};
    BibleItemDraft character;
    character.id = QStringLiteral("character"); character.itemType = QStringLiteral("character");
    character.name = QStringLiteral("角色名"); character.description = QStringLiteral("CHARACTER_SENTINEL");
    character.details = {{"goal", "GOAL_SENTINEL"}, {"costume", "COSTUME_SENTINEL"},
        {"unknownPrivate", "UNKNOWN_PRIVATE_SENTINEL"}};
    character.references.append(BibleItemDraft::Reference{QStringLiteral("PRIVATE_SOURCE_PATH"), QStringLiteral("PRIVATE_REFERENCE_PURPOSE")});
    BibleItemDraft setting;
    setting.id = QStringLiteral("setting"); setting.itemType = QStringLiteral("story_rule");
    setting.name = QStringLiteral("规则名"); setting.description = QStringLiteral("SETTING_SENTINEL");
    draft.bibleItems = {character, setting};
    auto selected = options(first.id, translation.id);
    selected.insert("includeScenes", true);
    QString error;
    auto snapshot = buildScriptExport(draft, QStringLiteral("测试作品"), selected, &error);
    require(!snapshot.isEmpty(), error);
    auto serialized = QJsonDocument::fromVariant(snapshot).toJson();
    require(serialized.contains("TRANSLATED_SENTINEL") && !serialized.contains("ORIGINAL_SENTINEL")
        && !serialized.contains("SECOND_EPISODE_SENTINEL") && !serialized.contains("PRIVATE_")
        && !serialized.contains("CHARACTER_SENTINEL") && !serialized.contains("SETTING_SENTINEL"),
        QStringLiteral("未选正文、私密备注或附录进入预览快照。"));
    require(snapshot.value("preview").toString().count(QStringLiteral("INT. ROOM - NIGHT")) == 2,
        QStringLiteral("场次表没有使用所选译稿的标题。"));
    selected.insert("includeNotes", true); selected.insert("includeVersionInfo", true);
    selected.insert("includeCharacters", true); selected.insert("includeSettings", true);
    snapshot = buildScriptExport(draft, QStringLiteral("测试作品"), selected, &error);
    serialized = QJsonDocument::fromVariant(snapshot).toJson();
    require(serialized.contains("PRIVATE_NOTE_SENTINEL") && serialized.contains("PRIVATE_EDITION_SENTINEL")
        && serialized.contains("CHARACTER_SENTINEL") && serialized.contains("SETTING_SENTINEL")
        && serialized.contains("GOAL_SENTINEL") && serialized.contains("COSTUME_SENTINEL")
        && snapshot.value("preview").toString().contains(QStringLiteral("常用服装：COSTUME_SENTINEL"))
        && !serialized.contains("UNKNOWN_PRIVATE_SENTINEL")
        && !serialized.contains("PRIVATE_SOURCE_PATH") && !serialized.contains("PRIVATE_REFERENCE_PURPOSE"),
        QStringLiteral("勾选附录后字段范围错误。"));
    selected.insert("scope", "project");
    require(buildScriptExport(draft, QStringLiteral("测试作品"), selected, &error).isEmpty(), QStringLiteral("没有明确选择第二集版本仍能全剧导出。"));
    selected.insert("versionIds", QVariantMap{{first.id, translation.id}, {second.id, "current"}});
    snapshot = buildScriptExport(draft, QStringLiteral("测试作品"), selected, &error);
    require(snapshot.value("selections").toList().size() == 2 && snapshot.value("preview").toString().contains("SECOND_EPISODE_SENTINEL"), error);
    selected.insert("versionIds", QVariantMap{{first.id, "missing"}, {second.id, "current"}});
    require(buildScriptExport(draft, QStringLiteral("测试作品"), selected, &error).isEmpty(), QStringLiteral("缺失译稿被替换成当前稿。"));
}

void verifyExportWorkflow()
{
    QTemporaryDir library;
    QTemporaryDir outputs;
    ProjectController project;
    require(project.setLibraryRoot(library.path()) && project.createProject(QStringLiteral("导出集成验证"), {}), project.errorMessage());
    require(project.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("原稿只能留在作品中")), project.errorMessage());
    require(project.createScriptVersion(QStringLiteral("English"), QStringLiteral("translation")), project.errorMessage());
    const auto version = project.scriptVersions().last().toMap();
    const auto versionId = version.value("id").toString();
    const auto blockId = version.value("blocks").toList().first().toMap().value("id").toString();
    require(project.updateScriptVersionBlock(versionId, blockId, QStringLiteral("The selected English screenplay.")), project.errorMessage());
    auto selected = options(project.currentEpisodeId(), versionId);
    DocumentExportController exporter(&project);
    require(exporter.prepare(selected) && !exporter.canExport(), exporter.errorMessage());
    const auto docx = QUrl::fromLocalFile(outputs.filePath(QStringLiteral("中文路径 English.docx")));
    require(!exporter.exportTo(docx) && !QFileInfo::exists(docx.toLocalFile()), QStringLiteral("未经确认就导出。"));
    exporter.setAcknowledged(true);
    require(exporter.exportTo(docx), exporter.errorMessage());
    waitUntil([&] { return exporter.state() != QStringLiteral("rendering"); });
    require(exporter.state() == QStringLiteral("completed") && exporter.outputUrl() == docx, exporter.errorMessage());
    const auto text = readOutput(docx.toLocalFile(), QStringLiteral("docx"));
    require(text.contains(QStringLiteral("The selected English screenplay."))
        && !text.contains(QStringLiteral("原稿只能留在作品中")) && !text.contains(QStringLiteral("PRIVATE_NOTE_SENTINEL")),
        QStringLiteral("实际 DOCX 含错误版本或未选择备注。"));
    const auto before = read(docx.toLocalFile());
    require(exporter.prepare(selected), exporter.errorMessage()); exporter.setAcknowledged(true);
    require(!exporter.exportTo(docx) && read(docx.toLocalFile()) == before, QStringLiteral("覆盖了已有输出。"));
    selected.insert("format", "pdf"); selected.insert("includeNotes", true);
    require(exporter.prepare(selected), exporter.errorMessage()); exporter.setAcknowledged(true);
    const auto pdf = QUrl::fromLocalFile(outputs.filePath(QStringLiteral("交付.pdf")));
    require(exporter.exportTo(pdf), exporter.errorMessage());
    waitUntil([&] { return exporter.state() != QStringLiteral("rendering"); });
    require(exporter.state() == QStringLiteral("completed"), exporter.errorMessage());
    const auto pdfText = readOutput(pdf.toLocalFile(), QStringLiteral("pdf"));
    require(pdfText.contains(QStringLiteral("The selected English screenplay.")) && pdfText.contains(QStringLiteral("PRIVATE_NOTE_SENTINEL"))
        && project.scriptText() == QStringLiteral("原稿只能留在作品中"), QStringLiteral("PDF 交付范围错误或导出修改了原稿。"));

    selected.insert("format", "fountain"); selected.insert("includeNotes", false);
    require(exporter.prepare(selected), exporter.errorMessage()); exporter.setAcknowledged(true);
    const auto fountain = QUrl::fromLocalFile(outputs.filePath(QStringLiteral("交付.fountain")));
    const auto preview = exporter.previewText().toUtf8();
    require(exporter.exportTo(fountain), exporter.errorMessage());
    waitUntil([&] { return exporter.state() != QStringLiteral("rendering"); });
    require(exporter.state() == QStringLiteral("completed") && read(fountain.toLocalFile()) == preview, exporter.errorMessage());
    const auto fountainText = readOutput(fountain.toLocalFile(), QStringLiteral("fountain"));
    require(fountainText.contains(QStringLiteral("The selected English screenplay."))
        && !fountainText.contains(QStringLiteral("原稿只能留在作品中")) && !fountainText.contains(QStringLiteral("PRIVATE_NOTE_SENTINEL")),
        QStringLiteral("Fountain 输出与所选译稿/字段不一致"));
    require(exporter.prepare(selected), exporter.errorMessage()); exporter.setAcknowledged(true);
    require(!exporter.exportTo(fountain) && read(fountain.toLocalFile()) == preview, QStringLiteral("覆盖了已有 Fountain 输出"));
    selected.insert("format", "fdx");
    require(exporter.prepare(selected), exporter.errorMessage());
    require(exporter.previewText().contains(QStringLiteral("The selected English screenplay."))
        && !exporter.previewText().contains("PRIVATE_NOTE_SENTINEL"), QStringLiteral("FDX 预览范围错误"));
    const auto fdx = QUrl::fromLocalFile(outputs.filePath(QStringLiteral("交付.fdx")));
    require(!exporter.exportTo(fdx), QStringLiteral("FDX 导出绕过确认"));
    exporter.setAcknowledged(true);
    require(exporter.exportTo(fdx), exporter.errorMessage());
    waitUntil([&] { return exporter.state() != QStringLiteral("rendering"); });
    require(exporter.state() == QStringLiteral("completed"), exporter.errorMessage());
    const auto fdxText = readOutput(fdx.toLocalFile(), "fdx");
    require(fdxText.contains(QStringLiteral("The selected English screenplay."))
        && !fdxText.contains("PRIVATE_NOTE_SENTINEL") && !fdxText.contains(QStringLiteral("原稿只能留在作品中")),
        QStringLiteral("FDX 所选版本或字段错误"));
    const auto fdxBytes = read(fdx.toLocalFile());
    require(exporter.prepare(selected), exporter.errorMessage()); exporter.setAcknowledged(true);
    require(!exporter.exportTo(fdx) && read(fdx.toLocalFile()) == fdxBytes, QStringLiteral("FDX 覆盖原文件"));
    selected.insert("format", "pdf");

    // 所选版本发生变化，必须重新预览，不得把旧勾选作为新内容的交付确认。
    require(exporter.prepare(selected), exporter.errorMessage()); exporter.setAcknowledged(true);
    require(project.updateScriptVersionBlock(versionId, blockId, QStringLiteral("Changed after preview.")), project.errorMessage());
    const auto stale = QUrl::fromLocalFile(outputs.filePath(QStringLiteral("stale.pdf")));
    require(!exporter.exportTo(stale) && !exporter.acknowledged() && !QFileInfo::exists(stale.toLocalFile()), QStringLiteral("导出了预览后变化的版本。"));
    require(exporter.prepare(selected), exporter.errorMessage()); exporter.setAcknowledged(true);
    require(!exporter.exportTo(QUrl::fromLocalFile(outputs.filePath(QStringLiteral("wrong.docx"))))
        && !exporter.exportTo(QUrl(QStringLiteral("https://example.invalid/out.pdf"))), QStringLiteral("接受了错误后缀或远程输出。"));

    DocumentExportController timeout(&project, nullptr, QCoreApplication::applicationFilePath(), 80);
    require(timeout.prepare(selected), timeout.errorMessage()); timeout.setAcknowledged(true);
    require(timeout.exportTo(stale), timeout.errorMessage());
    waitUntil([&] { return timeout.state() == QStringLiteral("failed"); });
    require(timeout.errorMessage().contains(QStringLiteral("超时")) && !QFileInfo::exists(stale.toLocalFile()), QStringLiteral("超时发布了不完整文件。"));
    DocumentExportController cancelled(&project, nullptr, QCoreApplication::applicationFilePath());
    require(cancelled.prepare(selected), cancelled.errorMessage()); cancelled.setAcknowledged(true);
    require(cancelled.exportTo(stale), cancelled.errorMessage()); cancelled.cancel();
    require(cancelled.state() == QStringLiteral("cancelled") && !QFileInfo::exists(stale.toLocalFile()), QStringLiteral("取消仍发布文件。"));
    DocumentExportController missing(&project, nullptr, outputs.filePath(QStringLiteral("missing-worker.exe")));
    require(missing.prepare(selected), missing.errorMessage()); missing.setAcknowledged(true);
    require(missing.exportTo(stale), missing.errorMessage());
    waitUntil([&] { return missing.state() == QStringLiteral("failed"); });
    require(!QFileInfo::exists(stale.toLocalFile()), QStringLiteral("工作进程缺失仍发布文件。"));

    QString error;
    const auto source = outputs.filePath(QStringLiteral("ready.tmp"));
    const auto occupied = outputs.filePath(QStringLiteral("occupied.pdf"));
    write(source, QByteArray("complete output")); write(occupied, QByteArray("existing unique content"));
    require(!sceneforge::documents::publishExportFile(source, occupied, &error)
        && read(occupied) == QByteArray("existing unique content"), QStringLiteral("最终发布覆盖了期间新建的文件。"));
    require(!sceneforge::documents::publishExportFile(source, outputs.filePath(QStringLiteral("missing/out.pdf")), &error),
        QStringLiteral("目标目录缺失时仍报告成功。"));
    const auto published = outputs.filePath(QStringLiteral("published.pdf"));
    require(sceneforge::documents::publishExportFile(source, published, &error) && read(published) == read(source), error);
}
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    if (app.arguments().size() == 5) { QTimer::singleShot(5000, &app, &QCoreApplication::quit); return app.exec(); }
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("DocumentExportTests"));
    try {
        verifySelectionRules();
        verifyExportWorkflow();
        std::cout << "导出字段与版本选择、真实文件读回、预览过期、取消、超时和发布保护通过。\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
