#include "../src/project/durationtarget.h"
#include "../src/project/qualityanalyzer.h"
#include "../src/project/storyboardanalyzer.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool condition, const QString& message,
             const std::source_location location = std::source_location::current())
{
    if (!condition) throw std::runtime_error(QStringLiteral("测试行 %1：%2").arg(location.line()).arg(message).toStdString());
}
QVariantMap finding(const QVariantMap& report, const QString& code, const QString& scope = {})
{
    for (const auto& value : report.value("findings").toList()) {
        const auto item = value.toMap();
        if (item.value("code") == code && (scope.isEmpty() || item.value("scopeId") == scope)) return item;
    }
    return {};
}
QVariantMap episodeSummary(const QVariantMap& report)
{
    return report.value("episodes").toList().first().toMap();
}
QVariantMap sceneSummary(const QVariantMap& report)
{
    return episodeSummary(report).value("scenes").toList().first().toMap();
}
ProjectDraft sample()
{
    ProjectDraft draft;
    EpisodeDraft episode;
    episode.id = QStringLiteral("episode");
    episode.title = QStringLiteral("第一集");
    episode.brief.targetDuration = QStringLiteral("10-12 秒");
    SceneDraft scene;
    scene.id = QStringLiteral("scene");
    scene.title = QStringLiteral("旧钟");
    scene.targetDurationSeconds = 10;
    episode.scenes.append(scene);
    ShotDraft first;
    first.id = QStringLiteral("first");
    first.sceneId = scene.id;
    first.design.durationSeconds = 3.25;
    ShotDraft second = first;
    second.id = QStringLiteral("second");
    second.sortOrder = 1;
    second.design.durationSeconds = 6.75;
    episode.shots = {first, second};
    draft.episodes.append(episode);
    return draft;
}
void verifyTargets()
{
    const QList<QPair<QString, DurationTarget>> targets{
        {QStringLiteral("1分30秒"), {90, 90}}, {QStringLiteral("01:30"), {90, 90}},
        {QStringLiteral("1.5 min"), {90, 90}}, {QStringLiteral("12至10秒"), {10, 12}},
        {QStringLiteral("0.1–0.3 S"), {0.1, 0.3}}, {QStringLiteral(" 0.25 "), {0.25, 0.25}},
        {QStringLiteral("1~2分钟"), {60, 120}}, {QStringLiteral("86400秒"), {86400, 86400}}};
    for (const auto& [text, expected] : targets) {
        const auto parsed = parseDurationTarget(text);
        require(parsed && parsed->minimumSeconds == expected.minimumSeconds && parsed->maximumSeconds == expected.maximumSeconds,
                QStringLiteral("目标解析失败：") + text);
    }
    for (const auto& text : {QString(), QStringLiteral("0"), QStringLiteral("-1"), QStringLiteral("1:60"),
             QStringLiteral("1分60秒"), QStringLiteral("待定"), QStringLiteral("NaN"), QStringLiteral("86400.1秒"),
             QStringLiteral("0-2秒"), QStringLiteral("999999999999999999999分1秒"),
             QString(400, QLatin1Char('9')) + QStringLiteral("分钟")}) {
        require(!parseDurationTarget(text), QStringLiteral("无效目标被接受：") + text.left(30));
    }
}
void verifyDurations()
{
    auto draft = sample();
    auto report = StoryboardAnalyzer::analyze(draft, {});
    require(sceneSummary(report).value("knownSeconds").toDouble() == 10
        && sceneSummary(report).value("state") == "within" && episodeSummary(report).value("state") == "within",
        QStringLiteral("小数秒合计或目标范围错误"));
    auto& episode = draft.episodes.first();
    episode.shots.last().design.durationSeconds = 0;
    report = StoryboardAnalyzer::analyze(draft, {});
    require(sceneSummary(report).value("state") == "incomplete"
        && sceneSummary(report).value("missingShotCount").toInt() == 1
        && finding(report, "storyboard_duration_under").isEmpty(), QStringLiteral("缺失时长被当作已知零秒"));
    episode.shots.first().design.durationSeconds = 15;
    report = StoryboardAnalyzer::analyze(draft, {});
    require(sceneSummary(report).value("state") == "over" && !sceneSummary(report).value("complete").toBool()
        && !finding(report, "storyboard_duration_over", "scene").isEmpty(), QStringLiteral("不完整但已超出的计划没有提示"));
    episode.shots.last().design.durationSeconds = 1;
    episode.shots.first().design.durationSeconds = 2;
    require(sceneSummary(StoryboardAnalyzer::analyze(draft, {})).value("state") == "under", QStringLiteral("完整计划不足未提示"));
    SceneDraft empty;
    empty.id = QStringLiteral("empty");
    episode.scenes.append(empty);
    report = StoryboardAnalyzer::analyze(draft, {});
    require(episodeSummary(report).value("state") == "incomplete" && !finding(report, "scene_shots_missing", "empty").isEmpty(),
        QStringLiteral("尚未分镜的场次被忽略"));
    episode.shots.last().sceneId = QStringLiteral("other-episode-scene");
    report = StoryboardAnalyzer::analyze(draft, {});
    require(episodeSummary(report).value("knownSeconds").toDouble() == 3
        && sceneSummary(report).value("knownSeconds").toDouble() == 2
        && episodeSummary(report).value("unlinkedShotCount").toInt() == 1
        && !finding(report, "shot_scene_missing", "second").isEmpty(), QStringLiteral("未关联镜头漏计或错配场次"));
    episode.brief.targetDuration = QStringLiteral("无效目标");
    require(episodeSummary(StoryboardAnalyzer::analyze(draft, {})).value("state") == "target_invalid", QStringLiteral("无效目标仍比较"));
    episode.shots.clear();
    require(episodeSummary(StoryboardAnalyzer::analyze(draft, {})).value("state") == "no_shots", QStringLiteral("空集被当作偏短"));
    draft = sample();
    draft.episodes[0].shots[0].design.durationSeconds = std::numeric_limits<double>::max();
    draft.episodes[0].shots[1].design.durationSeconds = std::numeric_limits<double>::max();
    report = StoryboardAnalyzer::analyze(draft, {});
    require(sceneSummary(report).value("state") == "overflow" && !sceneSummary(report).value("knownSeconds").isValid(),
        QStringLiteral("合计溢出未处理"));
    draft = sample();
    draft.episodes[0].brief.targetDuration = QStringLiteral("0.3秒");
    draft.episodes[0].shots[0].design.durationSeconds = 0.1;
    draft.episodes[0].shots[1].design.durationSeconds = 0.2;
    require(episodeSummary(StoryboardAnalyzer::analyze(draft, {})).value("state") == "within", QStringLiteral("浮点误差误报超出"));
}
void verifyFindings()
{
    auto draft = sample();
    auto& episode = draft.episodes.first();
    ScriptBlockDraft spoken;
    spoken.id = QStringLiteral("speech");
    spoken.blockType = QStringLiteral("dialogue");
    spoken.text = QStringLiteral("有人在吗？");
    episode.scriptBlocks.append(spoken);
    episode.shots.first().scriptBlockIds.append(spoken.id);
    auto report = QualityAnalyzer::analyze(draft, {});
    auto sound = finding(report, "shot_sound_missing", "first");
    require(!sound.isEmpty() && sound.value("shotId") == "first" && sound.value("episodeId") == "episode"
        && finding(report, "shot_sound_missing", "second").isEmpty(), QStringLiteral("声音提示没有使用明确关联"));

    ProjectDraft dialogueAudioDraft = draft;
    MediaAssetDraft dialogueAudio;
    dialogueAudio.id = QStringLiteral("dialogue-audio");
    dialogueAudio.mediaType = QStringLiteral("audio");
    dialogueAudioDraft.mediaAssets.append(dialogueAudio);
    dialogueAudioDraft.episodes[0].shots[0].mediaAssets.append(
        {dialogueAudio.id, QStringLiteral("dialogue"), 0});
    require(finding(QualityAnalyzer::analyze(dialogueAudioDraft, {}),
                    "shot_sound_missing", "first").isEmpty(),
            QStringLiteral("已关联对白音频时仍提示声音信息缺失。"));

    ProjectDraft narrationAudioDraft = draft;
    narrationAudioDraft.episodes[0].scriptBlocks[0].blockType = QStringLiteral("narration");
    MediaAssetDraft narrationAudio;
    narrationAudio.id = QStringLiteral("narration-audio");
    narrationAudio.mediaType = QStringLiteral("audio");
    narrationAudioDraft.mediaAssets.append(narrationAudio);
    narrationAudioDraft.episodes[0].shots[0].mediaAssets.append(
        {narrationAudio.id, QStringLiteral("narration"), 0});
    require(finding(QualityAnalyzer::analyze(narrationAudioDraft, {}),
                    "shot_sound_missing", "first").isEmpty(),
            QStringLiteral("已关联旁白音频时仍提示声音信息缺失。"));

    ProjectDraft voiceOverAudioDraft = draft;
    voiceOverAudioDraft.episodes[0].scriptBlocks[0].blockType = QStringLiteral("voice_over");
    MediaAssetDraft voiceOverAudio;
    voiceOverAudio.id = QStringLiteral("voice-over-audio");
    voiceOverAudio.mediaType = QStringLiteral("audio");
    voiceOverAudioDraft.mediaAssets.append(voiceOverAudio);
    voiceOverAudioDraft.episodes[0].shots[0].mediaAssets.append(
        {voiceOverAudio.id, QStringLiteral("narration"), 0});
    require(finding(QualityAnalyzer::analyze(voiceOverAudioDraft, {}),
                    "shot_sound_missing", "first").isEmpty(),
            QStringLiteral("画外音段落没有接受旁白用途的音频关联。"));

    ProjectDraft wrongTypeAudioDraft = draft;
    MediaAssetDraft videoWithSpeechUsage;
    videoWithSpeechUsage.id = QStringLiteral("video-with-dialogue-usage");
    videoWithSpeechUsage.mediaType = QStringLiteral("video");
    wrongTypeAudioDraft.mediaAssets.append(videoWithSpeechUsage);
    wrongTypeAudioDraft.episodes[0].shots[0].mediaAssets.append(
        {videoWithSpeechUsage.id, QStringLiteral("dialogue"), 0});
    require(!finding(QualityAnalyzer::analyze(wrongTypeAudioDraft, {}),
                     "shot_sound_missing", "first").isEmpty(),
            QStringLiteral("非音频素材不能消除对白声音提示。"));

    ProjectDraft musicOnlyDraft = draft;
    MediaAssetDraft music;
    music.id = QStringLiteral("music-audio");
    music.mediaType = QStringLiteral("audio");
    musicOnlyDraft.mediaAssets.append(music);
    musicOnlyDraft.episodes[0].shots[0].mediaAssets.append(
        {music.id, QStringLiteral("music"), 0});
    require(!finding(QualityAnalyzer::analyze(musicOnlyDraft, {}),
                     "shot_sound_missing", "first").isEmpty(),
            QStringLiteral("音乐素材被误认为对白或旁白音频。"));

    ProjectDraft staleAudioDraft = draft;
    staleAudioDraft.episodes[0].shots[0].mediaAssets.append(
        {QStringLiteral("removed-audio"), QStringLiteral("dialogue"), 0});
    require(!finding(QualityAnalyzer::analyze(staleAudioDraft, {}),
                     "shot_sound_missing", "first").isEmpty(),
            QStringLiteral("失效的对白素材关联不应消除声音提示。"));

    ProjectDraft mismatchedAudioDraft = draft;
    MediaAssetDraft mismatchedAudio;
    mismatchedAudio.id = QStringLiteral("narration-audio");
    mismatchedAudio.mediaType = QStringLiteral("audio");
    mismatchedAudioDraft.mediaAssets.append(mismatchedAudio);
    mismatchedAudioDraft.episodes[0].shots[0].mediaAssets.append(
        {mismatchedAudio.id, QStringLiteral("narration"), 0});
    require(!finding(QualityAnalyzer::analyze(mismatchedAudioDraft, {}),
                     "shot_sound_missing", "first").isEmpty(),
            QStringLiteral("旁白素材不应消除对白的声音提示。"));

    ProjectDraft mixedSpeechDraft = draft;
    ScriptBlockDraft narrationBlock;
    narrationBlock.id = QStringLiteral("narration");
    narrationBlock.blockType = QStringLiteral("voice_over");
    narrationBlock.text = QStringLiteral("旁白内容");
    mixedSpeechDraft.episodes[0].scriptBlocks.append(narrationBlock);
    mixedSpeechDraft.episodes[0].shots[0].scriptBlockIds.append(narrationBlock.id);
    MediaAssetDraft mixedDialogueAudio;
    mixedDialogueAudio.id = QStringLiteral("dialogue-audio");
    mixedDialogueAudio.mediaType = QStringLiteral("audio");
    mixedSpeechDraft.mediaAssets.append(mixedDialogueAudio);
    mixedSpeechDraft.episodes[0].shots[0].mediaAssets.append(
        {mixedDialogueAudio.id, QStringLiteral("dialogue"), 0});
    require(!finding(QualityAnalyzer::analyze(mixedSpeechDraft, {}),
                     "shot_sound_missing", "first").isEmpty(),
            QStringLiteral("混合对白和旁白时，缺少旁白音轨仍应提示。"));

    require(!finding(report, "shot_subject_missing").isEmpty() && !finding(report, "shot_action_missing").isEmpty(),
        QStringLiteral("基础字段缺失未提示"));
    QVariantMap statuses{{sound.value("id").toString(), QStringLiteral("ignored")}};
    report = QualityAnalyzer::analyze(draft, statuses);
    require(finding(report, "shot_sound_missing", "first").value("status") == "ignored", QStringLiteral("忽略状态丢失"));
    episode.scriptBlocks.first().text = QStringLiteral("新的对白依据");
    report = QualityAnalyzer::analyze(draft, statuses);
    require(finding(report, "shot_sound_missing", "first").value("id") != sound.value("id")
        && finding(report, "shot_sound_missing", "first").value("status").toString().isEmpty(), QStringLiteral("新依据沿用旧忽略"));
    episode.shots.first().design.soundNotes = QStringLiteral("画外音");
    episode.shots.first().design.subject = QStringLiteral("旧钟");
    episode.shots.first().design.action = QStringLiteral("固定静止画面");
    const auto before = shotDesignToJson(episode.shots.first().design);
    report = QualityAnalyzer::analyze(draft, statuses);
    require(finding(report, "shot_sound_missing").isEmpty() && finding(report, "shot_subject_missing", "first").isEmpty()
        && finding(report, "shot_action_missing", "first").isEmpty()
        && shotDesignToJson(episode.shots.first().design) == before
        && episode.scriptBlocks.first().text == QStringLiteral("新的对白依据"), QStringLiteral("补充字段仍误报或检查修改内容"));
}
void save(ProjectController& controller)
{
    controller.retrySave();
    QElapsedTimer timer;
    timer.start();
    while (controller.saveStatus() != QStringLiteral("saved") && timer.elapsed() < 5000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(controller.saveStatus() == QStringLiteral("saved"), controller.errorMessage());
}
void verifyPersistence()
{
    QTemporaryDir directory;
    ProjectController controller;
    require(controller.setLibraryRoot(directory.filePath(QStringLiteral("作品库")))
        && controller.createProject(QStringLiteral("检查记录"), {}, QStringLiteral("series"))
        && controller.createScene(), controller.errorMessage());
    const auto scene = controller.scenes().first().toMap().value("id").toString();
    require(controller.createShot(scene), controller.errorMessage());
    const auto shot = controller.shots().first().toMap().value("id").toString();
    require(!controller.setShotScene(shot, {}), QStringLiteral("不应允许没有所属场次的正式镜头"));
    require(controller.createScene(), controller.errorMessage());
    const auto otherScene = controller.scenes().last().toMap().value("id").toString();
    const auto block = controller.scriptBlocks().first().toMap().value("id").toString();
    require(controller.setShotScriptBlock(shot, block, true) && controller.createVisualReference(scene), controller.errorMessage());
    const auto reference = controller.visualReferences().first().toMap().value("id").toString();
    require(controller.setVisualReferenceShot(reference, shot, true), controller.errorMessage());
    const auto path = controller.currentProjectPath();
    const auto before = controller.shots();
    controller.runQualityCheck();
    auto missing = finding(controller.qualityReport(), "shot_duration_missing", shot);
    const auto id = missing.value("id").toString();
    require(controller.setQualityFindingStatus(id, QStringLiteral("ignored")) && controller.shots() == before,
        QStringLiteral("忽略提示改动了镜头"));
    save(controller);
    require(controller.closeProject() && controller.openProject(path), controller.errorMessage());
    controller.runQualityCheck();
    require(finding(controller.qualityReport(), "shot_duration_missing", shot).value("status") == "ignored",
        QStringLiteral("重开丢失复核状态"));
    require(controller.setShotScene(shot, otherScene) && controller.qualityReport().isEmpty(), QStringLiteral("关联变化未废弃报告"));
    require(controller.shots().first().toMap().value("scriptBlockIds").toStringList().contains(block)
        && controller.visualReferences().first().toMap().value("shotIds").toStringList().contains(shot),
        QStringLiteral("改变场次丢失其他关联"));
    require(!controller.setQualityFindingStatus(id, QStringLiteral("addressed")), QStringLiteral("过期报告可继续处理"));
    controller.runQualityCheck();
    require(finding(controller.qualityReport(), "shot_scene_missing").isEmpty()
        && finding(controller.qualityReport(), "shot_duration_missing", shot).value("status").toString().isEmpty(),
        QStringLiteral("关联修复后没有更新依据"));
    const auto linked = controller.shots();
    require(!controller.setShotScene(shot, QStringLiteral("invalid")) && controller.shots() == linked,
        QStringLiteral("接受了无效场次"));
    require(controller.setShotContentStatus(shot, QStringLiteral("confirmed")) && controller.setShotScene(shot, otherScene)
        && controller.shots().first().toMap().value("contentStatus") == "confirmed", QStringLiteral("重复关联重置确认"));
    save(controller);
    bool referenceReview = false;
    for (const auto& value : controller.storyImpacts()) {
        const auto impact = value.toMap();
        if (impact.value("sourceItemId") == shot && impact.value("visualReferenceId") == reference) referenceReview = true;
    }
    require(referenceReview, QStringLiteral("场次变化没有提示关联文字参考复核"));
    require(controller.closeProject() && controller.openProject(path)
        && controller.shots().first().toMap().value("sceneId") == otherScene, QStringLiteral("关联未持久化"));
    controller.runQualityCheck();
    const auto freshId = finding(controller.qualityReport(), "shot_duration_missing", shot).value("id").toString();
    require(controller.setQualityFindingStatus(freshId, QStringLiteral("addressed"))
        && controller.setQualityFindingStatus(freshId, QStringLiteral("open")), controller.errorMessage());
    require(!controller.setQualityFindingStatus(freshId, QStringLiteral("unexpected")), QStringLiteral("非法处理状态被接受"));
    save(controller);
    require(controller.closeProject(), controller.errorMessage());
    ProjectRepository repository;
    ProjectInfo source;
    QString error;
    const auto library = directory.filePath(QStringLiteral("作品库"));
    require(repository.setLibraryRoot(library, &error) && repository.openProject(path, &source, &error), error);
    ProjectDraft draft;
    require(repository.loadDraft(&draft, &error), error);
    const auto sourceReport = StoryboardAnalyzer::analyze(draft, {});
    repository.closeProject();
    const auto package = directory.filePath(QStringLiteral("分镜.sfpackage"));
    ProjectInfo restored;
    require(ProjectPackageService::createPackage(source, package, ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(package, library, &restored, &error)
        && repository.openProject(restored.path, nullptr, &error) && repository.loadDraft(&draft, &error), error);
    require(StoryboardAnalyzer::analyze(draft, {}).value("episodes") == sourceReport.value("episodes"),
        QStringLiteral("资料包恢复改变分镜汇总或场次关联"));
    repository.closeProject();
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("StoryboardAnalysisTests"));
    try {
        verifyTargets();
        verifyDurations();
        verifyFindings();
        verifyPersistence();
        std::cout << "Storyboard analysis checks passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
