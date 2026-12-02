#include "../src/documents/documentimportcontroller.h"
#include "../src/documents/importdraftstore.h"
#include "../src/project/projectcontroller.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

#include <functional>
#include <iostream>
#include <stdexcept>

using sceneforge::project::ProjectController;
using sceneforge::documents::DocumentImportController;

namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}
QByteArray bytes(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), QStringLiteral("测试文件无法读取。"));
    return file.readAll();
}
void write(const QString& path, const QByteArray& data)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), QStringLiteral("测试文件无法写入。"));
}
void waitUntil(const std::function<bool()>& condition)
{
    QElapsedTimer elapsed;
    elapsed.start();
    while (!condition() && elapsed.elapsed() < 15000) {
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(condition(), QStringLiteral("等待异步导入超时。"));
}
void save(ProjectController& project)
{
    project.retrySave();
    waitUntil([&] { return project.saveStatus() == QStringLiteral("saved")
        || project.saveStatus() == QStringLiteral("failed"); });
    require(project.saveStatus() == QStringLiteral("saved"), project.errorMessage());
}
QString fixture(const QString& relative)
{
    return QString::fromUtf8(DOCUMENT_FIXTURES) + QLatin1Char('/') + relative;
}
void sql(const QString& projectPath, const QString& statement)
{
    const auto connection = QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(QDir(projectPath).filePath(QStringLiteral("project.sqlite")));
        require(db.open(), QStringLiteral("测试连接失败。"));
        QSqlQuery query(db);
        require(query.exec(statement), QStringLiteral("测试 SQL 失败：") + statement);
    }
    QSqlDatabase::removeDatabase(connection);
}
void review(DocumentImportController& importer)
{
    importer.reviewModel()->reviewAll();
    importer.setAcknowledged(true);
    require(importer.canConfirm(), QStringLiteral("核对后仍不能确认导入。"));
}
void beginAndWait(DocumentImportController& importer, const QString& path)
{
    require(importer.begin(QUrl::fromLocalFile(path)), importer.errorMessage());
    waitUntil([&] { return importer.state() != QStringLiteral("reading"); });
    require(importer.state() == QStringLiteral("review"), importer.errorMessage());
}
void verifyExistingEpisodePlan()
{
    QTemporaryDir temp;
    ProjectController project;
    require(project.setLibraryRoot(temp.path()) && project.createProject("Series import", {}, "series"), project.errorMessage());
    const auto first = project.currentEpisodeId();
    require(project.createEpisode("Second"), project.errorMessage());
    const auto second = project.currentEpisodeId();
    require(project.selectEpisode(first), project.errorMessage());
    save(project);
    DocumentImportController importer(&project);
    beginAndWait(importer, fixture("docx/representative.docx"));
    require(importer.includeExistingEpisode(second) && importer.addPlannedEpisode("Third"), importer.errorMessage());
    const auto third = importer.episodePlan().last().toMap().value("id").toString();
    require(importer.assignEpisode(1, second) && importer.assignEpisode(2, third, true), importer.errorMessage());
    require(project.episodes().size() == 2, "Plan changed project before confirmation");
    require(importer.suspend(), importer.errorMessage());
    const auto savedId = importer.savedDrafts().first().toMap().value("id").toString();
    require(importer.resume(savedId) && importer.episodePlan().size() == 3, importer.errorMessage());
    const auto before = project.scriptText();
    require(project.selectEpisode(second) && project.updateScriptBlock(project.scriptBlocks().first().toMap().value("id").toString(), "action", "External change"), project.errorMessage());
    save(project);
    review(importer);
    require(!importer.confirm() && project.episodes().size() == 2 && project.documentImports().isEmpty(), "Stale target partly committed import");
    require(project.selectEpisode(first) && project.scriptText() == before, "First target changed after rejected import");
    require(importer.refreshPlannedTargets(), importer.errorMessage());
    review(importer);
    require(importer.confirm() && project.episodes().size() == 3, importer.errorMessage());
    const auto report = project.documentImports().first().toMap().value("report").toMap();
    require(report.value("targets").toList().size() == 3 && !project.scriptVersions().isEmpty(), "Multi-target audit or original version missing");
    const auto projectPath = project.currentProjectPath();
    require(project.closeProject() && project.openProject(projectPath) && project.selectEpisode(second)
        && project.scriptText().contains("External change") && project.scriptVersions().size() == 1, project.errorMessage());
    require(project.selectEpisode(third) && !project.scriptText().isEmpty(), project.errorMessage());
    require(project.closeProject(), project.errorMessage());
}

void verifyPublicWordSample()
{
    QTemporaryDir temp;
    ProjectController project;
    require(project.setLibraryRoot(temp.path()) && project.createProject("Word sample", {}), project.errorMessage());
    DocumentImportController importer(&project);
    const auto path = fixture("docx/word-public.docx");
    const auto digest = QCryptographicHash::hash(bytes(path), QCryptographicHash::Sha256);
    require(digest.toHex() == "fba1c76b66ff30982e5281941ca1111eaeaeb092abb6dfbe1730bed3774f40b6", "Public Word sample digest changed");
    beginAndWait(importer, path);
    const auto rows = importer.reviewModel()->blocks();
    require(rows.size() == 2 && rows[0].toMap().value("text") == "python-docx was here!"
        && rows[1].toMap().value("text") == "python-docx was here too!", "Public Word paragraphs changed");
    review(importer); require(importer.confirm(), importer.errorMessage());
    require(QCryptographicHash::hash(bytes(project.importedSourceUrl(project.documentImports().first().toMap().value("id").toString()).toLocalFile()), QCryptographicHash::Sha256) == digest,
        "Public Word original not preserved");
    require(project.closeProject(), project.errorMessage());
}
bool restoreAndOpen(ProjectController& project, const QString& packagePath)
{
    QStringList existing;
    for (const auto& value : project.projects()) existing.append(value.toMap().value("id").toString());
    if (!project.restoreProjectPackage(packagePath)) return false;
    for (const auto& value : project.projects()) {
        const auto record = value.toMap();
        if (!existing.contains(record.value("id").toString())) return project.openProject(record.value("path").toString());
    }
    return false;
}

void verifyFountainWorkflow()
{
    QTemporaryDir library;
    QTemporaryDir external;
    ProjectController project;
    require(project.setLibraryRoot(library.path()), project.errorMessage());
    const auto source = QDir(external.path()).filePath(QStringLiteral("中文剧本.fountain"));
    require(QFile::copy(fixture(QStringLiteral("fountain/representative.fountain")), source), QStringLiteral("不能准备 Fountain 原件"));
    const auto original = bytes(source);
    DocumentImportController importer(&project);
    beginAndWait(importer, source);
    require(!project.hasOpenProject() && importer.reviewModel()->rowCount() == 14 && !importer.confirm(),
        QStringLiteral("Fountain 未确认就创建作品或候选数量错误"));
    const auto first = importer.reviewModel()->block(0);
    require(!first.value("included").toBool() && !first.value("notice").toString().isEmpty(), QStringLiteral("标题页未明确排除"));
    require(importer.reviewModel()->block(2).value("type") == "scene_heading"
        && importer.reviewModel()->block(4).value("type") == "character"
        && importer.reviewModel()->block(6).value("type") == "dialogue", QStringLiteral("类型建议没有传到审核模型"));
    require(importer.suspend(), importer.errorMessage());
    const auto drafts = importer.savedDrafts();
    require(drafts.size() == 1 && importer.resume(drafts.first().toMap().value("id").toString()), importer.errorMessage());
    require(importer.reviewModel()->block(0) == first && !importer.canConfirm(), QStringLiteral("恢复改变类型、排除或核对状态"));
    review(importer);
    require(importer.confirm(), importer.errorMessage());
    const auto text = project.scriptText();
    require(text.contains("The last reel is still here.") && !text.contains("local note") && !text.contains("boneyard")
        && !text.contains("Title:") && project.documentImports().size() == 1, QStringLiteral("隐藏内容进入正式剧本或导入记录丢失"));
    const auto id = project.documentImports().first().toMap().value("id").toString();
    require(bytes(project.importedSourceUrl(id).toLocalFile()) == original && bytes(source) == original,
        QStringLiteral("Fountain 原件未保留"));
    const auto path = project.currentProjectPath();
    require(project.closeProject() && project.openProject(path) && project.scriptText() == text,
        QStringLiteral("Fountain 导入作品不能重开"));
    QTemporaryDir packages;
    require(project.createProjectPackageWithOptions(packages.path(), {}), project.errorMessage());
    const auto files = QDir(packages.path()).entryList({QStringLiteral("*.sfpackage")}, QDir::Dirs);
    require(files.size() == 1 && project.closeProject()
        && restoreAndOpen(project, QDir(packages.path()).filePath(files.first())), project.errorMessage());
    require(project.scriptText() == text && bytes(project.importedSourceUrl(id).toLocalFile()) == original,
        QStringLiteral("资料包未恢复 Fountain 正文和原件"));
}

void verifyFdxWorkflow()
{
    QTemporaryDir library;
    ProjectController project;
    require(project.setLibraryRoot(library.path()), project.errorMessage());
    const auto source = fixture(QStringLiteral("fdx/final-draft-v5.fdx"));
    const auto original = bytes(source);
    DocumentImportController importer(&project);
    beginAndWait(importer, source);
    require(!project.hasOpenProject() && !importer.confirm(), QStringLiteral("FDX 未确认写入"));
    int included = 0, excluded = 0;
    for (int i = 0; i < importer.reviewModel()->rowCount(); ++i) {
        const auto row = importer.reviewModel()->block(i);
        if (row.value("included").toBool()) ++included;
        else { ++excluded; require(!row.value("notice").toString().isEmpty(), QStringLiteral("扩展缺少损失说明")); }
    }
    require(included == 16 && excluded == 49, QStringLiteral("FDX 基础语义或扩展范围错误"));
    require(importer.suspend(), importer.errorMessage());
    require(importer.resume(importer.savedDrafts().first().toMap().value("id").toString()), importer.errorMessage());
    require(!importer.canConfirm(), QStringLiteral("草稿恢复绕过确认"));
    review(importer);
    require(importer.confirm(), importer.errorMessage());
    const auto sourceId = project.documentImports().first().toMap().value("id").toString();
    const auto text = project.scriptText();
    const auto path = project.currentProjectPath();
    require(text.contains("Because he helps us test this screenplay.") && project.scriptBlocks().size() == 16,
        QStringLiteral("FDX 正文丢失或扩展混入"));
    require(bytes(project.importedSourceUrl(sourceId).toLocalFile()) == original, QStringLiteral("FDX 原件未归档"));
    require(project.closeProject() && project.openProject(path) && project.scriptText() == text, project.errorMessage());
    QTemporaryDir packages;
    require(project.createProjectPackageWithOptions(packages.path(), {}), project.errorMessage());
    const auto package = QDir(packages.path()).entryList({"*.sfpackage"}, QDir::Dirs).first();
    require(project.closeProject() && restoreAndOpen(project, QDir(packages.path()).filePath(package)), project.errorMessage());
    require(project.scriptText() == text && bytes(project.importedSourceUrl(sourceId).toLocalFile()) == original
        && bytes(source) == original, QStringLiteral("FDX 恢复或源文件保护失败"));
    require(project.closeProject(), project.errorMessage());
}

void verifyMergedConversionNotices()
{
    QTemporaryDir library;
    QTemporaryDir external;
    ProjectController project;
    require(project.setLibraryRoot(library.path()), project.errorMessage());
    const auto source = QDir(external.path()).filePath(QStringLiteral("merge.fountain"));
    const auto original = QStringLiteral("!普通正文\n\n!含 *强调* 的正文\n\n~歌词内容\n").toUtf8();
    write(source, original);
    DocumentImportController importer(&project);
    beginAndWait(importer, source);
    auto* model = importer.reviewModel();
    require(model->rowCount() == 3, QStringLiteral("合并样例段落数错误"));
    const auto emphasis = model->block(1).value("notice").toString();
    const auto lyrics = model->block(2).value("notice").toString();
    require(!emphasis.isEmpty() && !lyrics.isEmpty() && emphasis != lyrics, QStringLiteral("样例缺少两种转换提示"));
    review(importer);
    require(model->mergeNext(0) && model->mergeNext(0) && !importer.canConfirm(), QStringLiteral("合并后未要求重新核对"));
    const auto notice = model->block(0).value("notice").toString();
    require(notice.contains(emphasis) && notice.contains(lyrics), QStringLiteral("后一段转换说明在合并后丢失"));
    require(model->split(0, 2) && model->mergeNext(0) && model->block(0).value("notice").toString() == notice,
        QStringLiteral("拆分再合并丢失或重复堆积转换提示"));
    require(importer.suspend(), importer.errorMessage());
    const auto id = importer.savedDrafts().first().toMap().value("id").toString();
    require(importer.resume(id) && model->block(0).value("notice").toString() == notice,
        QStringLiteral("草稿恢复丢失合并后的转换提示"));
    review(importer);
    require(importer.confirm(), importer.errorMessage());
    const auto path = project.currentProjectPath();
    require(project.closeProject() && project.openProject(path), project.errorMessage());
    const auto record = project.documentImports().first().toMap();
    const auto report = record.value("report").toMap().value("blocks").toList();
    require(report.size() == 1 && report.first().toMap().value("notice").toString() == notice,
        QStringLiteral("保存重开丢失合并后的转换提示"));
    require(bytes(project.importedSourceUrl(record.value("id").toString()).toLocalFile()) == original
        && bytes(source) == original, QStringLiteral("合并改动了原件"));
}

void verifyImportWorkflow()
{
    QTemporaryDir library;
    QTemporaryDir external;
    ProjectController project;
    require(project.setLibraryRoot(library.path()) && project.createProject(QStringLiteral("导入测试"), {}, QStringLiteral("series")), project.errorMessage());
    require(project.updateDraftField(QStringLiteral("scriptText"), QStringLiteral("已有剧本不能被覆盖")), project.errorMessage());
    save(project);
    const auto firstEpisode = project.currentEpisodeId();
    require(project.createEpisode(QStringLiteral("第二集")), project.errorMessage());
    const auto secondEpisode = project.currentEpisodeId();
    require(project.selectEpisode(firstEpisode), project.errorMessage());
    save(project);
    require(project.saveStatus() == QStringLiteral("saved"), QStringLiteral("空白新剧集未能保存：") + project.errorMessage());
    const auto path = project.currentProjectPath();
    const auto source = QDir(external.path()).filePath(QStringLiteral("中文 剧本.docx"));
    require(QFile::copy(fixture(QStringLiteral("docx/representative.docx")), source), QStringLiteral("无法准备中文路径样例。"));
    const auto original = bytes(source);
    DocumentImportController importer(&project);
    beginAndWait(importer, source);
    require(importer.reviewModel()->rowCount() == 16 && project.documentImports().isEmpty()
        && project.scriptText() == QStringLiteral("已有剧本不能被覆盖"), QStringLiteral("预览阶段修改了正式剧本。"));
    require(!importer.confirm(), QStringLiteral("未核对结果即可确认。"));
    require(importer.chooseTarget(secondEpisode), QStringLiteral("无法选择第二集。"));
    auto* model = importer.reviewModel();
    require(model->edit(0, QStringLiteral("scene_heading"), QStringLiteral("内景 · 修表店 · 夜"), true), QStringLiteral("无法校正场景标题。"));
    require(model->edit(1, QStringLiteral("character"), QStringLiteral("林舟"), true), QStringLiteral("无法校正角色。"));
    require(model->edit(2, QStringLiteral("dialogue"), QStringLiteral("这封信，迟到了十年。"), true), QStringLiteral("无法校正对白。"));
    require(model->edit(3, QStringLiteral("action"), QStringLiteral("推门而入。"), false), QStringLiteral("无法排除段落。"));
    review(importer);
    require(model->edit(2, QStringLiteral("dialogue"), QStringLiteral("这封信迟到了十年。"), true)
        && !importer.canConfirm(), QStringLiteral("编辑后没有重置核对状态。"));
    review(importer);

    // 保存失败必须回滚整个导入；取消后自动保存不得把失败候选写回。
    const auto before = project.scriptText();
    const auto versionCount = project.scriptVersions().size();
    sql(path, QStringLiteral("CREATE TRIGGER fail_import BEFORE INSERT ON document_imports BEGIN SELECT RAISE(ABORT, 'injected'); END"));
    require(!importer.confirm() && project.scriptText() == before && project.documentImports().isEmpty()
        && project.scriptVersions().size() == versionCount, QStringLiteral("保存失败留下部分剧本或版本。"));
    sql(path, QStringLiteral("DROP TRIGGER fail_import"));
    require(importer.confirm(), importer.errorMessage());
    require(project.documentImports().size() == 1 && project.scenes().size() == 1
        && project.scriptVersions().size() == versionCount + 1, QStringLiteral("导入记录、场次或原稿未保存。"));
    const auto acceptedText = project.scriptText();
    require(acceptedText.contains(QStringLiteral("林舟")) && acceptedText.contains(QStringLiteral("这封信迟到了十年。"))
        && !acceptedText.contains(QStringLiteral("推门而入。")), QStringLiteral("没有只追加选择后的校正文字。"));
    require(!importer.confirm() && project.scriptText() == acceptedText, QStringLiteral("重复确认造成重复写入。"));
    const auto record = project.documentImports().first().toMap();
    const auto report = record.value("report").toMap().value("blocks").toList();
    require(report[3].toMap().value("original").toString() == model->block(3).value("original").toString()
        && !report[3].toMap().value("included").toBool(), QStringLiteral("未采用原文没有保留在导入记录中。"));
    const auto sourceUrl = project.importedSourceUrl(record.value("id").toString());
    require(!sourceUrl.isEmpty() && bytes(sourceUrl.toLocalFile()) == original && bytes(source) == original,
        QStringLiteral("保留原件或外部源文件发生变化。"));
    require(project.selectEpisode(firstEpisode) && project.scriptText() == QStringLiteral("已有剧本不能被覆盖"), QStringLiteral("修改了非目标剧集。"));
    require(project.closeProject() && project.openProject(path) && project.selectEpisode(secondEpisode)
        && project.scriptText() == acceptedText && project.documentImports().size() == 1,
        QStringLiteral("重开后导入结果或来源丢失。"));

    beginAndWait(importer, source);
    review(importer);
    require(project.createScriptBlock(QStringLiteral("action")), project.errorMessage());
    require(!importer.confirm() && project.documentImports().size() == 1, QStringLiteral("目标变更后采纳了过期结果。"));
    importer.cancel();
    save(project);
    require(project.closeProject() && project.openProject(path) && project.documentImports().size() == 1,
        QStringLiteral("取消或失败候选被自动保存为正式导入。"));

    // 源文件在预览后被外部更改时，确认必须保留本次读取的快照。
    beginAndWait(importer, source);
    write(source, QByteArray("external edit"));
    review(importer);
    require(importer.confirm(), importer.errorMessage());
    const auto secondRecord = project.documentImports().last().toMap();
    require(bytes(project.importedSourceUrl(secondRecord.value("id").toString()).toLocalFile()) == original
        && bytes(source) == QByteArray("external edit"), QStringLiteral("导入快照与候选不一致或改写了源文件。"));

    // 完整资料包保留来源；排除故事时不能从媒体或校正记录泄露原剧本。
    QTemporaryDir packages;
    require(project.createProjectPackageWithOptions(packages.path(), {}), project.errorMessage());
    const auto packagePaths = QDir(packages.path()).entryList({QStringLiteral("*.sfpackage")}, QDir::Dirs);
    require(packagePaths.size() == 1, QStringLiteral("完整资料包未创建。"));
    require(project.closeProject() && restoreAndOpen(project, QDir(packages.path()).filePath(packagePaths.first())), project.errorMessage());
    require(project.documentImports().size() == 2
        && !project.importedSourceUrl(record.value("id").toString()).isEmpty(), QStringLiteral("资料包恢复丢失导入来源。"));
    QTemporaryDir noMedia;
    require(project.createProjectPackageWithOptions(noMedia.path(), {{QStringLiteral("media"), false}}), project.errorMessage());
    const auto noMediaPath = QDir(noMedia.path()).filePath(QDir(noMedia.path()).entryList({QStringLiteral("*.sfpackage")}, QDir::Dirs).first());
    require(project.closeProject() && restoreAndOpen(project, noMediaPath)
        && project.documentImports().size() == 2
        && project.importedSourceUrl(record.value("id").toString()).isEmpty()
        && project.errorMessage().contains(QStringLiteral("原件缺失")), QStringLiteral("未打包原件时没有明确提示缺失。"));
    QTemporaryDir filtered;
    require(project.createProjectPackageWithOptions(filtered.path(), {{QStringLiteral("storyAndScript"), false}}), project.errorMessage());
    const auto filteredPath = QDir(filtered.path()).filePath(QDir(filtered.path()).entryList({QStringLiteral("*.sfpackage")}, QDir::Dirs).first());
    require(!QFileInfo::exists(QDir(filteredPath).filePath(QStringLiteral("media/originals/script-imports"))), QStringLiteral("排除剧本时仍复制了导入原件。"));
    require(project.closeProject() && restoreAndOpen(project, filteredPath) && project.documentImports().isEmpty(), QStringLiteral("排除剧本时仍恢复了导入记录。"));
}

void verifyImportSourceRecovery()
{
    for (const auto& relative : {QStringLiteral("docx/representative.docx"),
                                QStringLiteral("pdf/libreoffice-writer.pdf"),
                                QStringLiteral("fountain/representative.fountain")}) {
        QTemporaryDir library;
        QTemporaryDir external;
        ProjectController project;
        require(project.setLibraryRoot(library.path()) && project.createProject(QStringLiteral("补回原件"), {}), project.errorMessage());
        DocumentImportController importer(&project);
        beginAndWait(importer, fixture(relative));
        review(importer);
        require(importer.confirm(), importer.errorMessage());
        const auto projectId = project.currentProjectId();
        const auto projectPath = project.currentProjectPath();
        const auto records = project.documentImports();
        const auto importId = records.first().toMap().value("id").toString();
        const auto archivedPath = project.importedSourceUrl(importId).toLocalFile();
        const auto original = bytes(archivedPath);
        const auto text = project.scriptText();
        const auto blocks = project.scriptBlocks();
        const auto versions = project.scriptVersions();
        const auto renamedSource = QDir(external.path()).filePath(QStringLiteral("改名后的原件.data"));
        write(renamedSource, original);
        const auto wrongSource = QDir(external.path()).filePath(QFileInfo(archivedPath).fileName());
        write(wrongSource, QByteArray("same name, different content"));
        require(QFile::remove(archivedPath), QStringLiteral("无法准备原件缺失条件"));
        require(project.previewProjectPackage(QUrl::fromLocalFile(external.path()), {}), project.errorMessage());
        const auto packagePreview = project.projectPackagePreview();
        // 资料包预览会先保存草稿；恢复原件的时间基线必须取自该准备步骤之后。
        const auto savedAt = project.lastSavedAt();

        require(!project.restoreImportedSource(projectId, importId, QUrl::fromLocalFile(wrongSource))
            && !QFileInfo::exists(archivedPath) && project.projectPackagePreview() == packagePreview,
            QStringLiteral("同名但不同内容的文件被错误补入或改变了预览"));
        require(!project.restoreImportedSource(QStringLiteral("another-project"), importId, QUrl::fromLocalFile(renamedSource))
            && !project.restoreImportedSource(projectId, QStringLiteral("unknown-import"), QUrl::fromLocalFile(renamedSource))
            && !project.restoreImportedSource(projectId, importId, QUrl(QStringLiteral("https://example.invalid/original.docx")))
            && !project.restoreImportedSource(projectId, importId, QUrl::fromLocalFile(renamedSource + QStringLiteral(".missing")))
            && !QFileInfo::exists(archivedPath), QStringLiteral("错误身份或无效来源仍写入原件"));

        // 用同名普通文件阻断原件目录，确定性模拟目标不可写；已有内容不得被替换。
        const auto directory = QFileInfo(archivedPath).absolutePath();
        require(QDir().rmdir(directory), QStringLiteral("无法准备原件目录占用条件"));
        write(directory, QByteArray("occupied"));
        require(!project.restoreImportedSource(projectId, importId, QUrl::fromLocalFile(renamedSource))
            && bytes(directory) == QByteArray("occupied"), QStringLiteral("目标不可写时覆盖了已有文件"));
        require(QFile::remove(directory), QStringLiteral("无法清理测试占用文件"));

        require(project.restoreImportedSource(projectId, importId, QUrl::fromLocalFile(renamedSource)), project.errorMessage());
        require(project.projectPackagePreview().isEmpty() && bytes(archivedPath) == original
            && bytes(renamedSource) == original && project.documentImports() == records
            && project.scriptText() == text && project.scriptBlocks() == blocks
            && project.scriptVersions() == versions && project.lastSavedAt() == savedAt,
            QStringLiteral("补回原件改变了剧本、版本、来源记录或外部文件"));
        require(project.restoreImportedSource(projectId, importId, QUrl::fromLocalFile(renamedSource))
            && QDir(directory).entryList({QStringLiteral(".source-*")}, QDir::Files | QDir::Hidden).isEmpty(),
            QStringLiteral("重复恢复产生副本或遗留临时文件"));
        write(archivedPath, QByteArray("existing different data"));
        require(!project.restoreImportedSource(projectId, importId, QUrl::fromLocalFile(renamedSource))
            && bytes(archivedPath) == QByteArray("existing different data"), QStringLiteral("覆盖了已有的不同内容"));
        require(QFile::remove(archivedPath)
            && project.restoreImportedSource(projectId, importId, QUrl::fromLocalFile(renamedSource)), project.errorMessage());
        require(project.closeProject() && project.openProject(projectPath)
            && bytes(project.importedSourceUrl(importId).toLocalFile()) == original
            && project.documentImports() == records && project.scriptText() == text
            && project.scriptVersions() == versions, QStringLiteral("重开后恢复原件或记录不一致"));
    }
}

void verifyDraftRecoveryAndNewProject()
{
    using sceneforge::documents::ImportDraftStore;
    QTemporaryDir library;
    ProjectController project;
    require(project.setLibraryRoot(library.path()), project.errorMessage());
    QString draftId;
    QString expectedProjectId;
    QByteArray manifest;
    QString firstId;
    QString secondId;
    {
        DocumentImportController importer(&project);
        beginAndWait(importer, fixture(QStringLiteral("docx/representative.docx")));
        require(importer.newProject() && !project.hasOpenProject() && project.projects().isEmpty(),
                QStringLiteral("文档预览提前创建了作品。"));
        expectedProjectId = importer.target().value("projectId").toString();
        auto* model = importer.reviewModel();
        model->edit(0, QStringLiteral("action"), QStringLiteral("第一集 雨夜"), true);
        model->edit(1, QStringLiteral("dialogue"), QStringLiteral("第一集正文"), true);
        model->edit(2, QStringLiteral("action"), QStringLiteral("Episode 2: Morning"), true);
        model->edit(3, QStringLiteral("dialogue"), QStringLiteral("第二集正文"), true);
        require(importer.suggestEpisodes() && importer.episodePlan().size() == 2,
                QStringLiteral("明确集标题未生成分集建议。"));
        firstId = importer.episodePlan()[0].toMap().value("id").toString();
        secondId = importer.episodePlan()[1].toMap().value("id").toString();
        require(model->block(1).value("episodeId").toString() == firstId
            && model->block(2).value("episodeId").toString() == secondId
            && !model->mergeNext(1), QStringLiteral("分集边界错误或允许跨集合并。"));
        require(!importer.suggestEpisodes() && importer.episodePlan().size() == 2,
                QStringLiteral("重复建议静默覆盖了人工计划。"));
        require(importer.configureNewProject(QStringLiteral("文档新作品"), QStringLiteral("series"))
            && !importer.configureNewProject(QStringLiteral("文档新作品"), QStringLiteral("single_short")),
                QStringLiteral("多集计划被静默改为单集。"));
        require(importer.renamePlannedEpisode(secondId, QStringLiteral("第二集 · 清晨")), importer.errorMessage());
        require(importer.assignEpisode(1, secondId) && importer.assignEpisode(1, firstId), importer.errorMessage());
        require(model->split(1, 2) && model->block(2).value("episodeId").toString() == firstId
            && model->mergeNext(1), QStringLiteral("拆分段落没有继承集归属。"));
        review(importer);
        require(importer.suspend(), importer.errorMessage());
        require(importer.savedDrafts().size() == 1 && !project.hasOpenProject(), QStringLiteral("暂存创建了正式作品或丢失草稿。"));
        draftId = importer.savedDrafts().first().toMap().value("id").toString();
    }
    DocumentImportController restored(&project);
    require(restored.resume(draftId) && !restored.acknowledged()
        && restored.episodePlan().size() == 2
        && restored.reviewModel()->block(3).value("text").toString() == QStringLiteral("第二集正文"),
        QStringLiteral("新会话未恢复校正和分集计划，或沿用了确认授权。"));
    DocumentImportController competing(&project);
    require(!competing.discardSavedDraft(draftId), QStringLiteral("另一窗口可以删除正在编辑的草稿。"));
    require(!competing.resume(draftId) && competing.errorMessage().contains(QStringLiteral("另一窗口")),
        QStringLiteral("同一导入草稿可被同时编辑。"));
    require(competing.cancel() && restored.savedDrafts().size() == 1, QStringLiteral("未获得锁的窗口删除了他人的草稿。"));
    require(restored.addPlannedEpisode(QStringLiteral("空集")), restored.errorMessage());
    const auto emptyId = restored.episodePlan().last().toMap().value("id").toString();
    review(restored);
    require(!restored.confirm() && !project.hasOpenProject(), QStringLiteral("空分集导致半成品作品被发布。"));
    project.refreshProjects();
    require(project.projects().isEmpty() && project.libraryIssues().isEmpty(), QStringLiteral("临时目录被当作作品或异常目录。"));
    require(restored.removePlannedEpisode(emptyId), restored.errorMessage());
    review(restored);
    require(restored.suspend(), restored.errorMessage());
    const auto draftDirectory = ImportDraftStore::directory(library.path(), draftId, false);
    const auto manifestPath = QDir(draftDirectory).filePath(QStringLiteral("draft.json"));
    manifest = bytes(manifestPath);
    require(restored.resume(draftId), restored.errorMessage());
    review(restored);
    require(restored.confirm() && project.currentProjectId() == expectedProjectId
        && project.currentProjectName() == QStringLiteral("文档新作品")
        && project.currentProjectType() == QStringLiteral("series") && project.episodes().size() == 2,
        restored.errorMessage());
    require(project.selectEpisode(firstId) && project.scriptText().contains(QStringLiteral("第一集"))
        && !project.scriptText().contains(QStringLiteral("第二集正文")), QStringLiteral("第一集内容被错误归属。"));
    require(project.selectEpisode(secondId) && project.scriptText().contains(QStringLiteral("第二集正文"))
        && project.currentEpisodeTitle() == QStringLiteral("第二集 · 清晨") && project.documentImports().size() == 1,
        QStringLiteral("第二集或跨集来源记录未保存。"));
    const auto path = project.currentProjectPath();
    const auto before = project.scriptText();
    require(restored.savedDrafts().isEmpty() && !restored.confirm(), QStringLiteral("确认后候选仍可重复写入。"));
    // 模拟提交已成功、暂存清理前进程终止的窗口。
    write(manifestPath, manifest);
    require(project.closeProject() && restored.resume(draftId)
        && restored.state() == QStringLiteral("accepted") && project.documentImports().size() == 1
        && project.selectEpisode(secondId) && project.scriptText() == before, QStringLiteral("恢复已提交草稿造成重复写入。"));
    require(project.closeProject() && project.openProject(path) && project.episodes().size() == 2,
        QStringLiteral("重开新作品丢失分集。"));

    // 析构前立即编辑，没有等待自动保存计时器，重建控制器仍应恢复最后一次修改。
    QString existingId;
    {
        DocumentImportController editing(&project);
        beginAndWait(editing, fixture(QStringLiteral("docx/representative.docx")));
        editing.reviewModel()->edit(0, QStringLiteral("action"), QStringLiteral("退出前最后一次校正"), true);
        existingId = editing.savedDrafts().first().toMap().value("id").toString();
    }
    DocumentImportController recovered(&project);
    require(recovered.resume(existingId)
        && recovered.reviewModel()->block(0).value("text").toString() == QStringLiteral("退出前最后一次校正"),
        QStringLiteral("退出时最后一次修改未保存。"));
    const auto oldTarget = project.currentEpisodeId();
    require(recovered.suspend(), recovered.errorMessage());
    require(project.createScriptBlock(QStringLiteral("action")), project.errorMessage());
    save(project);
    require(recovered.resume(existingId), recovered.errorMessage());
    review(recovered);
    require(!recovered.confirm() && recovered.errorMessage().contains(QStringLiteral("发生变化")),
        QStringLiteral("跨会话恢复绕过了过期目标检查。"));
    require(recovered.chooseTarget(oldTarget), recovered.errorMessage());
    review(recovered);
    require(recovered.confirm(), recovered.errorMessage());

    // 原子清单写入失败时，暂存按钮必须失败，保留当前校正供重试。
    beginAndWait(recovered, fixture(QStringLiteral("docx/representative.docx")));
    const auto failedId = recovered.savedDrafts().first().toMap().value("id").toString();
    const auto failedManifest = QDir(ImportDraftStore::directory(library.path(), failedId, false)).filePath(QStringLiteral("draft.json"));
    require(QFile::remove(failedManifest) && QDir().mkdir(failedManifest), QStringLiteral("无法准备暂存失败样例。"));
    recovered.reviewModel()->edit(0, QStringLiteral("dialogue"), QStringLiteral("失败时保留此文本"), true);
    require(!recovered.flushDraft() && !recovered.suspend() && recovered.state() == QStringLiteral("review")
        && recovered.reviewModel()->block(0).value("text").toString() == QStringLiteral("失败时保留此文本"),
        QStringLiteral("暂存失败关闭了窗口或丢失校正。"));
    require(QDir().rmdir(failedManifest) && recovered.suspend() && recovered.errorMessage().isEmpty(), recovered.errorMessage());
    require(recovered.resume(failedId) && recovered.cancel() && recovered.savedDrafts().isEmpty(), recovered.errorMessage());
    require(!recovered.resume(QStringLiteral("../outside")), QStringLiteral("草稿恢复接受了越界身份。"));
    beginAndWait(recovered, fixture(QStringLiteral("docx/representative.docx")));
    const auto corruptId = recovered.savedDrafts().first().toMap().value("id").toString();
    require(recovered.suspend(), recovered.errorMessage());
    sceneforge::documents::ScriptImport stored;
    QString error;
    require(ImportDraftStore::load(library.path(), corruptId, &stored, &error), error);
    const auto originalBytes = bytes(stored.temporarySource);
    write(stored.temporarySource, QByteArray("changed persisted source"));
    require(!recovered.resume(corruptId) && recovered.errorMessage().contains(QStringLiteral("摘要不一致")),
        QStringLiteral("恢复未校验持久化原件摘要。"));
    write(stored.temporarySource, originalBytes);
    const auto corruptManifest = QDir(ImportDraftStore::directory(library.path(), corruptId, false)).filePath(QStringLiteral("draft.json"));
    const auto validManifest = bytes(corruptManifest);
    write(corruptManifest, QByteArray("{broken"));
    require(!recovered.resume(corruptId) && recovered.savedDrafts().size() == 1,
        QStringLiteral("损坏清单被当成有效候选，或从恢复列表中静默消失。"));
    write(corruptManifest, validManifest);
    require(recovered.resume(corruptId) && recovered.cancel(), recovered.errorMessage());
}

void verifyPdfAndFailures()
{
    QTemporaryDir library;
    ProjectController project;
    require(project.setLibraryRoot(library.path()) && project.createProject(QStringLiteral("PDF 测试"), {}), project.errorMessage());
    DocumentImportController importer(&project);
    beginAndWait(importer, fixture(QStringLiteral("pdf/libreoffice-writer.pdf")));
    require(importer.reviewModel()->rowCount() > 1 && !importer.warnings().isEmpty(), QStringLiteral("PDF 缺少逐页候选或提示。"));
    auto* model = importer.reviewModel();
    require(model->edit(0, QStringLiteral("action"), QStringLiteral("一二三四"), true)
        && model->split(0, 2) && model->block(0).value("text").toString() == QStringLiteral("一二")
        && model->mergeNext(0) && model->block(0).value("text").toString() == QStringLiteral("一二\n三四"), QStringLiteral("段落拆分合并失败。"));
    review(importer);
    require(importer.confirm(), importer.errorMessage());
    beginAndWait(importer, fixture(QStringLiteral("pdf/scan-image-only.pdf")));
    require(importer.reviewModel()->rowCount() == 1
        && importer.reviewModel()->block(0).value("original").toString().isEmpty()
        && importer.warnings().join(QLatin1Char('\n')).contains(QStringLiteral("不提供 OCR")), QStringLiteral("无文本 PDF 被误报为已识别。"));
    importer.reviewModel()->edit(0, QStringLiteral("action"), QStringLiteral("用户人工整理的扫描页内容"), true);
    review(importer);
    require(importer.confirm() && project.scriptText().contains(QStringLiteral("用户人工整理的扫描页内容")), importer.errorMessage());
    const auto imported = project.scriptText();
    beginAndWait(importer, fixture(QStringLiteral("docx/representative.docx")));
    const auto snapshot = importer.previewSourceUrl();
    require(snapshot.isLocalFile(), QStringLiteral("缺少对照原件入口。"));
    write(snapshot.toLocalFile(), QByteArray("changed preview snapshot"));
    review(importer);
    require(!importer.confirm() && project.scriptText() == imported, QStringLiteral("被修改的原件快照仍能导入。"));
    importer.cancel();
    QTemporaryDir bad;
    const auto invalid = QDir(bad.path()).filePath(QStringLiteral("broken.docx"));
    write(invalid, QByteArray("not a zip"));
    require(importer.begin(QUrl::fromLocalFile(invalid)), importer.errorMessage());
    waitUntil([&] { return importer.state() != QStringLiteral("reading"); });
    require(importer.state() == QStringLiteral("failed") && project.scriptText() == imported, QStringLiteral("坏文件改动了剧本。"));
    DocumentImportController slow(&project, nullptr, QCoreApplication::applicationFilePath(), 100);
    require(slow.begin(QUrl::fromLocalFile(fixture(QStringLiteral("docx/representative.docx")))) , slow.errorMessage());
    waitUntil([&] { return slow.state() == QStringLiteral("failed"); });
    require(slow.errorMessage().contains(QStringLiteral("超时")) && project.scriptText() == imported, QStringLiteral("超时处理失败。"));
    DocumentImportController cancelled(&project, nullptr, QCoreApplication::applicationFilePath());
    require(cancelled.begin(QUrl::fromLocalFile(fixture(QStringLiteral("docx/representative.docx")))), cancelled.errorMessage());
    cancelled.cancel();
    require(cancelled.state() == QStringLiteral("cancelled") && !cancelled.canConfirm()
        && project.scriptText() == imported, QStringLiteral("取消读取修改了正式内容。"));

    QTemporaryDir blockedLibrary;
    ProjectController blocked;
    require(blocked.setLibraryRoot(blockedLibrary.path()) && blocked.createProject(QStringLiteral("原件保存失败"), {}), blocked.errorMessage());
    const auto blockedPath = QDir(blocked.currentProjectPath()).filePath(QStringLiteral("media/originals/script-imports"));
    write(blockedPath, QByteArray("occupied"));
    DocumentImportController blockedImporter(&blocked);
    beginAndWait(blockedImporter, fixture(QStringLiteral("docx/representative.docx")));
    review(blockedImporter);
    require(!blockedImporter.confirm() && blocked.documentImports().isEmpty() && blocked.scriptText().isEmpty()
        && bytes(blockedPath) == QByteArray("occupied"), QStringLiteral("原件目录失败时仍改变剧本或覆盖文件。"));
}
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    // 作为受控的慢读取进程，用于确定性验证取消与超时。
    if (app.arguments().size() == 4) {
        QTimer::singleShot(5000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("DocumentImportTests"));
    try {
        verifyImportWorkflow();
        verifyExistingEpisodePlan();
        verifyPublicWordSample();
        verifyPdfAndFailures();
        verifyDraftRecoveryAndNewProject();
        verifyFountainWorkflow();
        verifyFdxWorkflow();
        verifyMergedConversionNotices();
        verifyImportSourceRecovery();
        std::cout << "文档导入预览、校正、原件保护、确认、保存失败、取消、超时、重开和资料包测试通过。\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
