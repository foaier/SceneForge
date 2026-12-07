#include "dialoguemediabatchplan.h"
#include "dialoguemediacontext.h"
#include "subtitlepreviewcontext.h"
#include "../project/projectcontroller.h"
#include <QSet>

namespace sceneforge::media {
DialogueMediaBatchPlan planFormalSubtitleBatch(const project::ProjectController& projects, const QString& language,
                                             const QVariantMap& videoByShot)
{
    DialogueMediaBatchPlan plan;
    QVariantList tracks, lines, contexts;
    QSet<QString> covered;
    const auto matches = [&](const QVariant& value) {
        return value.toString().trimmed().compare(language.trimmed(), Qt::CaseInsensitive) == 0;
    };
    for (const auto& value : projects.subtitleTracks()) {
        const auto track = value.toMap();
        if (!matches(track.value("language"))) continue;
        tracks.append(track);
        const auto segments = track.value("segments").toList();
        for (const auto& item : segments) {
            const auto cue = item.toMap();
            const auto lineId = cue.value("dialogueId").toString(), candidateId = cue.value("candidateId").toString();
            const auto context = dialogueMediaContext(projects, lineId, candidateId);
            contexts.append(dialogueMediaIdentity(context));
            const auto candidate = context.value("candidate").toMap(), line = context.value("line").toMap();
            if (candidate.value("status") == "accepted" && matches(line.value("language"))) covered.insert(lineId);
            const auto shotId = track.value("shotId").toString(), videoId = videoByShot.value(shotId).toString();
            QVariantList choices;
            QString videoName;
            for (const auto& reference : context.value("references").toList()) {
                const auto asset = reference.toMap();
                if (asset.value("mediaType") != "video") continue;
                choices.append(QVariantMap{{"id", asset.value("id")}, {"sourceName", asset.value("sourceName")}});
                if (asset.value("id") == videoId) videoName = asset.value("sourceName").toString();
            }
            DialogueMediaBatchEntry entry;
            entry.formalSubtitle = {{"trackId", track.value("id")}, {"trackRevisionId", track.value("revisionId")},
                {"language", track.value("language")}, {"shotId", shotId}, {"cue", cue}, {"peers", segments}};
            entry.row = {{"rowId", cue.value("id")}, {"lineId", lineId}, {"text", line.isEmpty() ? cue.value("text") : line.value("text")},
                {"language", track.value("language")}, {"candidateId", candidateId}, {"audioName", candidate.value("title")},
                {"audioFileName", candidate.value("asset").toMap().value("sourceName")}, {"shotId", shotId},
                {"shotTitle", track.value("coordinateLabel")}, {"videoName", videoName}, {"videoChoices", choices}, {"selectedVideoId", videoId},
                {"savedCue", cue}, {"trackId", track.value("id")}, {"trackRevisionId", track.value("revisionId")},
                {"subtitleName", QStringLiteral("正式字幕 · ") + track.value("language").toString()},
                {"staleAudio", candidate.value("stale").toBool()}, {"sourcesVerified", false}, {"lineAvailable", !line.isEmpty()}};
            auto error = subtitleMediaScopeError(track, context);
            entry.row.insert("canSelectVideo", error.isEmpty());
            if (error.isEmpty() && videoId.isEmpty()) {
                entry.row.insert("state", "missing_video");
                error = QStringLiteral("请在详情中明确选择本镜头视频；此选择用于本语言中同镜头的所有字幕段。");
            } else if (error.isEmpty()) {
                entry.ready = prepareDialogueMediaCheck(context, videoId, {}, false, &entry.input, &error);
                entry.row.insert("state", entry.ready ? "pending" : "input_error");
            } else entry.row.insert("state", "input_error");
            entry.row.insert("message", entry.ready ? QStringLiteral("待检查当前正式字幕段及所选视频，不读取文件字幕，也不修改确认状态。") : error);
            plan.entries.append(entry);
        }
    }
    // 没有字幕的对白也属于本语言检查范围；孤立的字幕段已经在上面的轨列表中保留。
    for (const auto& value : projects.dialogueLines()) {
        const auto line = value.toMap();
        if (!matches(line.value("language"))) continue;
        lines.append(line);
        const auto lineId = line.value("id").toString();
        if (covered.contains(lineId)) continue;
        QVariantMap accepted;
        for (const auto& audio : line.value("audioCandidates").toList()) if (audio.toMap().value("status") == "accepted") accepted = audio.toMap();
        DialogueMediaBatchEntry entry;
        entry.row = {{"rowId", QStringLiteral("line:") + lineId}, {"lineId", lineId}, {"text", line.value("text")},
            {"language", line.value("language")}, {"candidateId", accepted.value("id")}, {"lineAvailable", true},
            {"state", accepted.isEmpty() ? "missing_audio" : "missing_subtitle"}, {"sourcesVerified", false},
            {"message", accepted.isEmpty() ? QStringLiteral("本句尚未采用录音，不能核对正式字幕。")
                : QStringLiteral("本句已采用录音尚无对应的正式字幕段，请先从该录音创建字幕。")}};
        plan.entries.append(entry);
    }
    plan.baseline = {{"projectId", projects.currentProjectId()}, {"root", projects.currentProjectPath()},
        {"episodeId", projects.currentEpisodeId()}, {"language", language.trimmed()}, {"formalSubtitles", true},
        {"tracks", tracks}, {"lines", lines}, {"contexts", contexts}, {"videoByShot", videoByShot}};
    return plan;
}
}
