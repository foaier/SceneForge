#include "soundmixplan.h"
#include "../media/pcmmixrenderer.h"
#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
QVariantMap soundMixPlan(const ProjectDraft& draft, const QString& episodeId, const QString& language,
                        const QString& sceneId, const QString& shotId)
{
    const auto ep = std::find_if(draft.episodes.cbegin(), draft.episodes.cend(), [&](const auto& item) { return item.id == episodeId; });
    if (ep == draft.episodes.cend() || language.trimmed().isEmpty()) return {};
    if (!sceneId.isEmpty() && std::none_of(ep->scenes.cbegin(), ep->scenes.cend(), [&](const auto& s) { return s.id == sceneId; })) return {};
    if (!shotId.isEmpty() && (sceneId.isEmpty() || std::none_of(ep->shots.cbegin(), ep->shots.cend(), [&](const auto& s) { return s.id == shotId && s.sceneId == sceneId; }))) return {};
    QVariantList sources, issues;
    const auto issue = [&](const QString& level, const QString& title, const QString& detail) {
        issues.append(QVariantMap{{"level", level}, {"title", title}, {"detail", detail}});
    };
    QHash<QString, qint64> offsets, lengths;
    offsets.insert(QString{}, 0);
    qint64 sceneStart = 0;
    for (const auto& scene : ep->scenes) {
        if (!sceneId.isEmpty() && scene.id != sceneId) continue;
        offsets.insert(scene.id, sceneStart);
        qint64 shotStart = sceneStart;
        bool any = false;
        for (const auto& shot : ep->shots) {
            if (shot.sceneId != scene.id || (!shotId.isEmpty() && shot.id != shotId)) continue;
            any = true; offsets.insert(shot.id, shotStart);
            const auto duration = qRound64(shot.design.durationSeconds * 1000);
            lengths.insert(shot.id, duration);
            shotStart = shotStart < 0 || duration <= 0 ? -1 : shotStart + duration;
        }
        // 无镜头或前置镜头时长未知时，不用场次目标时长猜测下一场的起点。
        sceneStart = any ? shotStart : -1;
    }
    const auto included = [&](const QString& scene, const QString& shot) {
        if (!shotId.isEmpty()) return shot == shotId;
        if (!sceneId.isEmpty()) return scene == sceneId;
        return true;
    };
    const auto append = [&](const AudioClipDraft& clip, const QString& title, const QString& scene, const QString& shot,
                            qint64 start, double gain, bool dialogue, bool duck, bool unresolved, bool stale, bool targetMissing, const QString& purpose) {
        if (unresolved || targetMissing) { issue("error", title, QStringLiteral("声音位置或目标待重新确认，请先调整场次／镜头及开始位置。")); return; }
        const auto coordinate = shot.isEmpty() ? scene : shot;
        const auto offset = offsets.value(coordinate, -1);
        if (offset < 0) { issue("error", title, QStringLiteral("无法确定计划起点，请补齐前置镜头时长，或缩小到单镜头试听。")); return; }
        const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& a) { return a.id == clip.assetId; });
        if (asset == draft.mediaAssets.cend()) { issue("error", title, QStringLiteral("声音原件登记缺失。")); return; }
        const auto duration = (1000 * (clip.endFrame - clip.firstFrame) + clip.format.sampleRate - 1) / clip.format.sampleRate;
        if (!shot.isEmpty() && lengths.value(shot) > 0 && start + duration > lengths.value(shot))
            issue("warning", title, QStringLiteral("声音超出镜头计划时长，需要人工复核。"));
        if (clip.rightsStatus != "authorized") issue("warning", title, QStringLiteral("声音授权未知或有限制，请核对来源和使用范围：") + clip.rightsEvidence);
        if (stale) issue("warning", title, QStringLiteral("声音要求或对白已变化，请重新试听确认。"));
        for (const auto& value : voiceAuthorizationWarnings(draft, clip.assetId, purpose)) {
            const auto warning = value.toMap();
            issue("warning", title, QStringLiteral("关联声音授权需复核：") + warning.value("name").toString() + QStringLiteral("；") + warning.value("message").toString());
        }
        sources.append(QVariantMap{{"clip", audioClipMap(clip)}, {"title", title}, {"startMilliseconds", offset + start},
            {"gain", gain}, {"dialogue", dialogue}, {"duckForDialogue", duck},
            {"asset", QVariantMap{{"id", asset->id}, {"relativePath", asset->relativePath}, {"sha256", asset->sha256}, {"fileSize", asset->fileSize}}}});
    };
    for (const auto& cue : draft.soundCues) {
        if (cue.episodeId != episodeId || !included(cue.sceneId, cue.shotId)
            || (!cue.language.isEmpty() && cue.language.compare(language.trimmed(), Qt::CaseInsensitive) != 0)) continue;
        if (cue.muted || cue.gain == 0) { issue("info", cue.title, QStringLiteral("该项已静音，本次不读取或混入。")); continue; }
        const auto clip = std::find_if(cue.candidates.cbegin(), cue.candidates.cend(), [](const auto& a) { return a.status == "accepted"; });
        if (clip == cue.candidates.cend()) { issue("error", cue.title, QStringLiteral("尚未采用声音候选。")); continue; }
        append(*clip, cue.title, cue.sceneId, cue.shotId, cue.startMilliseconds, cue.gain, false, cue.duckForDialogue, cue.positionUnresolved,
            QJsonObject::fromVariantMap(clip->directionSnapshot) != QJsonObject::fromVariantMap(soundDirectionSnapshot(cue)),
            soundCueView(draft, cue).value("targetMissing").toBool(), cue.category == "music" ? QStringLiteral("music") : QStringLiteral("effect"));
    }
    for (const auto& line : draft.dialogueLines) {
        if (line.episodeId != episodeId || line.language.compare(language.trimmed(), Qt::CaseInsensitive) != 0) continue;
        const auto clip = std::find_if(line.audioCandidates.cbegin(), line.audioCandidates.cend(), [](const auto& a) { return a.status == "accepted"; });
        QString scene;
        if (clip != line.audioCandidates.cend() && !clip->shotId.isEmpty()) {
            const auto shot = std::find_if(ep->shots.cbegin(), ep->shots.cend(), [&](const auto& s) { return s.id == clip->shotId; });
            if (shot != ep->shots.cend()) scene = shot->sceneId;
        }
        // 缺少已采用录音时，用对白来源判断所选场次是否受影响；单镜头无法确认归属则明确提示遗漏。
        if (clip == line.audioCandidates.cend()) {
            if (sceneId.isEmpty() || line.sceneId == sceneId)
                issue(shotId.isEmpty() ? "error" : "warning", line.text.left(80), QStringLiteral("对白尚未采用录音，未混入本次试听。"));
            continue;
        }
        if (!included(scene, clip->shotId)) continue;
        // 静音对白不读取，也不触发其他声音的对白避让；候选原声试听仍可使用。
        if (clip->mixSettings.muted || clip->mixSettings.gain == 0) {
            issue("info", line.text.left(80), QStringLiteral("该句已在混音中静音，本次不读取或混入，也不触发对白避让。"));
            continue;
        }
        const auto view = dialogueAudioView(draft, line, *clip);
        append(*clip, line.text.left(80), {}, clip->shotId, clip->placementMilliseconds, clip->mixSettings.gain, true, false, clip->positionUnresolved,
            view.value("stale").toBool(), view.value("shotMissing").toBool(), line.speakerKind == "narration" ? QStringLiteral("narration") : QStringLiteral("dialogue"));
    }
    if (sources.isEmpty()) issue("error", QStringLiteral("没有声音"), QStringLiteral("当前范围内没有可混合试听的已采用声音。"));
    if (sources.size() > 64) issue("error", QStringLiteral("范围过大"), QStringLiteral("本机混合试听最多 64 个片段，请缩小范围。"));
    qint64 originalBytes = 0, decodedBytes = 0, durationFrames = 0;
    QSet<QString> preparedAssets;
    for (const auto& source : sources) {
        const auto value = source.toMap(); const auto clip = value.value("clip").toMap();
        const auto format = clip.value("format").toMap();
        const auto frames = clip.value("endFrame").toLongLong() - clip.value("firstFrame").toLongLong();
        const auto asset = value.value("asset").toMap(); const auto assetId = asset.value("id").toString();
        if (!preparedAssets.contains(assetId)) {
            preparedAssets.insert(assetId); originalBytes += asset.value("fileSize").toLongLong();
            decodedBytes += format.value("frameCount").toLongLong() * format.value("frameBytes").toLongLong();
        }
        const auto end = value.value("startMilliseconds").toLongLong() * 48
            + (frames * 48000 + format.value("sampleRate").toInt() - 1) / format.value("sampleRate").toInt();
        durationFrames = std::max(durationFrames, end);
        if (value.value("startMilliseconds").toLongLong() > 86400000)
            issue("error", value.value("title").toString(), QStringLiteral("计划起点超过 24 小时，请缩小到场次或镜头试听。"));
    }
    if (originalBytes > media::maximumMixPreparedBytes || decodedBytes > media::maximumMixPreparedBytes)
        issue("error", QStringLiteral("范围过大"), QStringLiteral("不同原件或解码数据合计超过 2 GiB，请缩小到场次或镜头。"));
    const bool fullPreviewAvailable = durationFrames <= media::maximumMixOutputBytes / 4;
    if (!fullPreviewAvailable) issue("warning", QStringLiteral("完整范围过长"), QStringLiteral("单次混音输出最多 2 GiB，请填写较短的试听区间。"));
    const bool valid = std::none_of(issues.cbegin(), issues.cend(), [](const auto& value) { return value.toMap().value("level") == "error"; });
    return {{"episodeId", episodeId}, {"language", language.trimmed()}, {"sceneId", sceneId}, {"shotId", shotId},
        {"sources", sources}, {"issues", issues}, {"ready", valid}, {"planned", true}, {"durationFrames", durationFrames},
        {"durationMilliseconds", (durationFrames * 1000 + media::pcmMixSampleRate - 1) / media::pcmMixSampleRate}, {"fullPreviewAvailable", fullPreviewAvailable}};
}
} // 命名空间 sceneforge::project
