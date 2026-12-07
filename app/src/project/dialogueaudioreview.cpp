#include "dialogueaudioreview.h"
#include "dialoguemedialink.h"
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
QVariantMap reviewDialogueAudio(const ProjectDraft& draft, const QString& episodeId,
                               const QString& language, const QSet<QString>& unavailableAssets)
{
    const auto episode = std::find_if(draft.episodes.cbegin(), draft.episodes.cend(), [&](const auto& item) { return item.id == episodeId; });
    if (episode == draft.episodes.cend() || language.trimmed().isEmpty()) return {};
    QVariantList findings;
    const auto add = [&](const QString& rule, const DialogueLineDraft& line, const QString& title, const QString& detail) {
        findings.append(QVariantMap{{"rule", rule}, {"lineId", line.id}, {"title", title}, {"detail", detail}, {"text", line.text}});
    };
    struct Range { const DialogueLineDraft* line; QString shot; qint64 first; qint64 last; };
    QList<Range> ranges;
    int lines = 0, accepted = 0, linked = 0;
    for (const auto& line : draft.dialogueLines) {
        if (line.episodeId != episodeId || line.language.trimmed().compare(language.trimmed(), Qt::CaseInsensitive) != 0) continue;
        ++lines;
        const auto audio = std::find_if(line.audioCandidates.cbegin(), line.audioCandidates.cend(), [](const auto& item) { return item.status == "accepted"; });
        if (audio == line.audioCandidates.cend()) {
            add("missing_audio", line, QStringLiteral("尚未采用录音"), QStringLiteral("请导入或选用本句的音频候选。")); continue;
        }
        ++accepted;
        for (const auto& track : draft.subtitleTracks) if (track.episodeId == episodeId)
            for (const auto& segment : track.segments) if (segment.dialogueId == line.id) {
                const auto state = subtitleSegmentView(draft, track, segment);
                if (state.value("status") != "reviewed") add("subtitle_revision", line, QStringLiteral("字幕修订与配音需复核"), state.value("message").toString());
                if (!state.value("differences").toString().isEmpty()) add("subtitle_difference", line, QStringLiteral("字幕与录音存在差异"), state.value("differences").toString());
            }
        const auto mediaLink = dialogueMediaLinkState(draft, line, *audio, unavailableAssets);
        if (mediaLink.value("status") == "linked") ++linked;
        else add(mediaLink.value("status") == "unlinked" ? "media_unlinked" : "media_link_stale", line,
            QStringLiteral("画面／字幕关联待确认"), mediaLink.value("message").toString());
        const auto view = dialogueAudioView(draft, line, *audio);
        if (unavailableAssets.contains(audio->assetId)) add("missing_file", line, QStringLiteral("已采用的录音原件缺失或大小变化"), QStringLiteral("请核对原件；原有候选记录仍保留。"));
        if (view.value("stale").toBool()) add("stale_audio", line, QStringLiteral("配音可能过期"), QStringLiteral("当前台词、源文或声音设定与录音快照不同，请对照试听。"));
        if (view.value("voiceSelectionStatus") == "different") add("voice_selection_difference", line, QStringLiteral("实际声音或语速不同于角色选择"), QStringLiteral("可能是本句临时调整；请试听核对，已有音频和采用状态保持不变。"));
        if (view.value("voiceSelectionStatus") == "unknown") add("voice_selection_unknown", line, QStringLiteral("角色声音匹配待试听"), QStringLiteral("此录音没有可比较的生成声音身份，不能自动判断是否符合角色选择。"));
        if (line.speakerKind == "unassigned" || dialogueLineView(draft, line).value("characterMissing").toBool())
            add("unknown_speaker", line, QStringLiteral("说话人待确认"), QStringLiteral("尚未指定说话人，或原角色已经移除。"));
        if (audio->rightsStatus == "unknown" || audio->rightsStatus == "pending") add("rights_pending", line, QStringLiteral("录音使用授权待确认"), QStringLiteral("记录未知授权不代表已获得商业使用权。"));
        if (audio->rightsStatus == "restricted") add("rights_restricted", line, QStringLiteral("录音有使用限制"), audio->rightsEvidence.isEmpty() ? QStringLiteral("请补充并核对限制范围。") : audio->rightsEvidence);
        for (const auto& value : voiceAuthorizationWarnings(draft, audio->assetId, line.speakerKind == "narration" ? QStringLiteral("narration") : QStringLiteral("dialogue"))) {
            const auto warning = value.toMap();
            add("voice_authorization", line, QStringLiteral("关联声音授权需复核：") + warning.value("name").toString(), warning.value("message").toString());
        }
        const qint64 duration = ((audio->endFrame - audio->firstFrame) * 1000 + audio->format.sampleRate - 1) / audio->format.sampleRate;
        if (audio->positionUnresolved) {
            add("unresolved_position", line, QStringLiteral("录音位置待重新确认"), QStringLiteral("作品结构或资料包范围变化后，请重新设置画面关联和开始位置。")); continue;
        }
        if (view.value("shotMissing").toBool()) {
            add("missing_shot", line, QStringLiteral("目标镜头已不存在"), QStringLiteral("请重新确认画面关联和开始位置。")); continue;
        }
        if (!audio->shotId.isEmpty()) {
            const auto shot = std::find_if(episode->shots.cbegin(), episode->shots.cend(), [&](const auto& item) { return item.id == audio->shotId; });
            if (shot != episode->shots.cend() && shot->design.durationSeconds > 0
                && audio->placementMilliseconds + duration > std::ceil(shot->design.durationSeconds * 1000))
                add("planned_duration", line, QStringLiteral("录音超出镜头计划时长"), QStringLiteral("这是与分镜预计时长的比较，实际视频时长尚未核验。"));
        }
        ranges.append({&line, audio->shotId, audio->placementMilliseconds, audio->placementMilliseconds + duration});
    }
    // 只比较相同语言且相同时间坐标（同一镜头，或均以本集为起点）的对白。
    std::sort(ranges.begin(), ranges.end(), [](const auto& a, const auto& b) {
        return a.shot != b.shot ? a.shot < b.shot : a.first < b.first;
    });
    const Range* longest = nullptr;
    for (const auto& range : ranges) {
        if (longest && range.shot == longest->shot && range.first < longest->last)
            add("overlap", *range.line, QStringLiteral("对白时间范围重叠"), QStringLiteral("与“%1”的已保存位置重叠；可能是有意同时发言，请人工复核。").arg(longest->line->text.left(80)));
        if (!longest || range.shot != longest->shot || range.last > longest->last) longest = &range;
    }
    const QVariantList pending{
        QVariantMap{{"title", QStringLiteral("完整文件校验")}, {"detail", QStringLiteral("本报告只检查文件存在性与大小；实际试听会核验完整 SHA-256。")}},
        QVariantMap{{"title", QStringLiteral("字幕、实际画面和口型")}, {"detail", QStringLiteral("本报告汇总已保存媒体关联是否缺失或需要复核，不重新解码实际文件。可在单句录音的“画面与字幕时间对照”中重新读取关联，再进入共同预览；也可按语言检查整集实际媒体时间。完整时间线与口型同步仍待完成。")}},
        QVariantMap{{"title", QStringLiteral("角色声音表演")}, {"detail", QStringLiteral("仅比较已记录的系统声音身份和语速；情绪、发音、音色表现及真人录音仍需试听，参数相同不代表表演符合要求。")}},
        QVariantMap{{"title", QStringLiteral("清晰度、峰值和混音")}, {"detail", QStringLiteral("此报告不分析波形。可在录音候选的“检查声音片段”中测量峰值、平均电平和低电平区间，再试听复核；混音另在声音管理中检查。未识别台词和对白清晰度，不能把没有提示当作已通过。")}}
    };
    return {{"episodeId", episodeId}, {"language", language.trimmed()}, {"lineCount", lines},
        {"acceptedCount", accepted}, {"linkedCount", linked}, {"findings", findings}, {"pendingChecks", pending}};
}
} // 命名空间 sceneforge::project
