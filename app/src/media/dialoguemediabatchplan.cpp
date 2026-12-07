#include "dialoguemediabatchplan.h"
#include "dialoguemediacontext.h"
#include "dialoguecandidate.h"
#include "../project/projectcontroller.h"

namespace sceneforge::media {
DialogueMediaBatchPlan planDialogueMediaBatch(const project::ProjectController& projects, const QString& language, bool signalOnly)
{
    DialogueMediaBatchPlan plan; QVariantList baselines;
    for (const auto& value : projects.dialogueLines()) {
        const auto line = value.toMap();
        if (line.value("language").toString().trimmed().compare(language.trimmed(), Qt::CaseInsensitive) != 0) continue;
        const auto lineId = line.value("id").toString();
        const auto snapshot = projects.dialogueAudioSnapshot(lineId);
        QVariantMap candidate;
        for (const auto& item : snapshot.value("candidates").toList()) if (item.toMap().value("status") == "accepted") candidate = item.toMap();
        DialogueMediaBatchEntry entry;
        entry.signalOnly = signalOnly;
        entry.row = {{"lineId", lineId}, {"text", line.value("text")}, {"language", line.value("language")},
            {"candidateId", candidate.value("id")}, {"audioName", candidate.value("title")},
            {"audioFileName", candidate.value("asset").toMap().value("sourceName")},
            {"staleAudio", candidate.value("stale").toBool()}, {"sourcesVerified", false}};
        auto context = dialogueMediaContext(projects, lineId, candidate.value("id").toString());
        // 文件外部变化由读取任务逐项报告；登记内容变化则让整个旧清单失效。
        auto identity = snapshot;
        QVariantList audioIdentities;
        for (const auto& item : identity.value("candidates").toList()) {
            auto audio = item.toMap(); audio.remove("fileMissing"); audioIdentities.append(audio);
        }
        identity.insert("candidates", audioIdentities);
        baselines.append(QVariantMap{{"snapshot", identity}, {"context", dialogueMediaIdentity(context)}});
        const auto saved = context.value("savedSelection").toMap();
        const auto link = saved.value("link").toMap();
        entry.row.insert("savedCue", link.value("cue"));
        entry.row.insert("shotTitle", context.value("shotTitle"));
        for (const auto& item : context.value("references").toList()) {
            const auto asset = item.toMap();
            if (asset.value("id") == link.value("videoAssetId")) entry.row.insert("videoName", asset.value("sourceName"));
            if (asset.value("id") == link.value("subtitleAssetId")) entry.row.insert("subtitleName", asset.value("sourceName"));
        }
        if (candidate.isEmpty()) {
            entry.row.insert("state", "missing_audio"); entry.row.insert("message", QStringLiteral("尚未采用本句录音，不能进行本次检查。"));
        } else if (signalOnly) {
            // 录音信号独立于画面位置，不因缺少镜头/字幕关系而跳过有效录音。
            QString error;
            entry.input.root = projects.currentProjectPath(); entry.input.audioAsset = candidate.value("asset").toMap();
            entry.ready = decodeDialogueCandidate(candidate, &entry.input.audio, &error);
            entry.row.insert("state", entry.ready ? "pending" : "input_error");
            entry.row.insert("message", entry.ready ? QStringLiteral("待测量已采用录音的源片段，不应用混音增益，不读取视频或字幕。") : error);
        } else if (saved.value("status") != "linked") {
            entry.row.insert("state", saved.value("status") == "unlinked" ? "unlinked" : "needs_review");
            entry.row.insert("message", saved.value("message"));
        } else {
            QString error;
            entry.ready = prepareDialogueMediaCheck(context, link.value("videoAssetId").toString(), link.value("subtitleAssetId").toString(), true, &entry.input, &error);
            entry.cue = link.value("cue").toMap();
            entry.row.insert("state", entry.ready ? "pending" : "input_error");
            entry.row.insert("message", entry.ready ? QStringLiteral("待读取已确认的视频及可选字幕；不会自动采用或修改关联。") : error);
        }
        plan.entries.append(entry);
    }
    plan.baseline = {{"projectId", projects.currentProjectId()}, {"root", projects.currentProjectPath()},
        {"episodeId", projects.currentEpisodeId()}, {"language", language.trimmed()}, {"signalOnly", signalOnly}, {"lines", baselines}};
    return plan;
}
} // 命名空间 sceneforge::media
