#include "sequenceinputs.h"
#include "editsequencecodec.h"
#include "shotmediaasset.h"
#include "sequenceimageinputs.h"
#include "sequencesubtitleoverlays.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
QJsonObject assetMap(const MediaAssetDraft& asset)
{
    return {{"id", asset.id}, {"type", asset.mediaType}, {"path", asset.relativePath}, {"sha256", asset.sha256},
        {"size", asset.fileSize}, {"format", asset.format}, {"name", asset.sourceName},
        {"rights", asset.rightsStatus}, {"sourceType", asset.sourceType}, {"createdAt", asset.createdAt}};
}
}
bool collectSequenceInputs(const ProjectDraft& draft, const QString& versionId,
    SequenceInputPlan* output, QString* error)
{
    if (error) error->clear();
    if (!output) return fail(error, QStringLiteral("缺少序列来源计划接收对象。"));
    const auto found = std::find_if(draft.editSequences.cbegin(), draft.editSequences.cend(),
        [&](const auto& s) { return s.versionId == versionId; });
    if (found == draft.editSequences.cend()
        || std::count_if(draft.editSequences.cbegin(), draft.editSequences.cend(), [&](const auto& s) { return s.versionId == versionId; }) != 1)
        return fail(error, QStringLiteral("所选剪辑版本不存在或身份重复。"));
    QByteArray encoded;
    if (!encodeEditSequence(*found, &encoded, error)) return false;
    const auto episode = std::find_if(draft.episodes.cbegin(), draft.episodes.cend(), [&](const auto& e) { return e.id == found->episodeId; });
    if (episode == draft.episodes.cend()) return fail(error, QStringLiteral("剪辑版本所属剧集不存在。"));
    const auto knownEpisode = [&](const QString& id) {
        return std::any_of(draft.episodes.cbegin(), draft.episodes.cend(), [&](const auto& item) { return item.id == id; });
    };
    SequenceInputPlan result; result.sequence = *found;
    if (!collectSequenceSubtitleOverlays(draft,*found,&result.subtitles,error)) return false;
    QJsonArray references, assets, subtitles, authorizations;
    if (!collectSequenceImages(draft, &result, &references, error)) return false;
    QSet<QString> assetIds;
    const auto issue = [&](const QString& clip, const QString& code, const QString& message) {
        result.issues.append({clip, code, message});
    };
    const auto addAsset = [&](const SequenceSource& source, const QString& type, const QString& clip) {
        const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& a) { return a.id == source.assetId; });
        if (asset == draft.mediaAssets.cend()) return fail(error, QStringLiteral("剪辑原件登记已缺失，不能按名称替换来源。"));
        if (!validateMediaAsset(*asset, error)) return false;
        const bool typeAllowed = asset->mediaType == type || (type == "audio" && asset->mediaType == "video");
        if (!typeAllowed || asset->sha256 != source.sha256)
            return fail(error, QStringLiteral("剪辑来源的类型或摘要与当前登记不一致，原版本保留。"));
        if (std::count_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& a) { return a.id == source.assetId; }) != 1)
            return fail(error, QStringLiteral("剪辑原件登记身份重复。"));
        if (asset->rightsStatus != "authorized") issue(clip, "asset_rights", QStringLiteral("该素材的使用授权需要复核。"));
        if (!assetIds.contains(asset->id)) {
            assetIds.insert(asset->id); result.assets.append(*asset); assets.append(assetMap(*asset));
        }
        return true;
    };
    for (const auto& track : found->videoTracks) for (const auto& clip : track.clips) {
        if (!addAsset(clip.source, "video", clip.id)) return false;
        QJsonObject reference{{"clipId", clip.id}};
        if (!clip.shotId.isEmpty()) {
            const ShotDraft* shot = nullptr; QString sourceEpisode;
            for (const auto& owner : draft.episodes) for (const auto& item : owner.shots) if (item.id == clip.shotId) { shot = &item; sourceEpisode = owner.id; }
            if (!shot) issue(clip.id, "shot_missing", QStringLiteral("原镜头已删除；剪辑仍保留原身份与时间。"));
            else {
                if (sourceEpisode != found->episodeId) issue(clip.id, "shot_other_episode", QStringLiteral("镜头来源位于其他分集，保留原镜头及素材关系。"));
                QJsonArray links;
                for (const auto& link : shot->mediaAssets)
                    links.append(QJsonObject{{"assetId", link.assetId}, {"usage", link.usage}, {"sortOrder", link.sortOrder}});
                reference["shot"] = QJsonObject{{"id", shot->id}, {"episodeId", sourceEpisode}, {"sceneId", shot->sceneId}, {"media", links}};
                if (std::none_of(shot->mediaAssets.cbegin(), shot->mediaAssets.cend(), [&](const auto& link) { return link.assetId == clip.source.assetId; }))
                    issue(clip.id, "shot_media_changed", QStringLiteral("镜头当前已不再关联该视频，剪辑不会自动换成新素材。"));
            }
        }
        references.append(reference);
    }
    for (const auto& track : found->audioTracks) for (const auto& clip : track.clips) {
        if (!addAsset(clip.source, "audio", clip.id)) return false;
        QJsonObject reference{{"clipId", clip.id}};
        const AudioClipDraft* candidate = nullptr;
        QString purpose;
        if (!clip.dialogueId.isEmpty()) {
            const auto* line = findDialogueLine(draft, clip.dialogueId);
            if (!line || !knownEpisode(line->episodeId))
                issue(clip.id, "dialogue_missing", QStringLiteral("原对白或所属分集已删除。"));
            else {
                if (line->episodeId != found->episodeId) issue(clip.id, "dialogue_other_episode", QStringLiteral("对白来源位于其他分集，继续核对其原候选、授权和内容变化。"));
                purpose = line->speakerKind == "narration" ? QStringLiteral("narration") : QStringLiteral("dialogue");
                const auto view = dialogueLineView(draft, *line);
                reference["dialogue"] = QJsonObject::fromVariantMap(view);
                reference["input"] = QJsonObject::fromVariantMap(dialogueAudioInput(draft, *line));
                if (line->speakerKind == "unassigned" || view.value("characterMissing").toBool())
                    issue(clip.id, "speaker_unknown", QStringLiteral("对白说话人未指定或原角色已不存在。"));
                if (view.value("sourceStatus") == "missing" || view.value("sourceStatus") == "changed"
                    || view.value("translationStale").toBool())
                    issue(clip.id, "script_changed", QStringLiteral("原稿或译稿来源已变化，请复核当前对白。"));
                if (line->language != found->language) issue(clip.id, "language_changed", QStringLiteral("原对白语言与剪辑语言不同。"));
                for (const auto& audio : line->audioCandidates) if (audio.id == clip.candidateId) {
                    candidate = &audio;
                    if (QJsonObject::fromVariantMap(audio.inputSnapshot) != QJsonObject::fromVariantMap(dialogueAudioInput(draft, *line)))
                        issue(clip.id, "dialogue_changed", QStringLiteral("对白或声音要求已变化，录音需要复核。"));
                }
            }
        } else if (!clip.soundCueId.isEmpty()) {
            const auto* cue = findSoundCue(draft, clip.soundCueId);
            if (!cue || !knownEpisode(cue->episodeId))
                issue(clip.id, "sound_missing", QStringLiteral("原声音条目或所属分集已删除。"));
            else {
                if (cue->episodeId != found->episodeId) issue(clip.id, "sound_other_episode", QStringLiteral("声音条目来源位于其他分集，继续核对其原候选、授权和内容变化。"));
                purpose = cue->category == "music" ? QStringLiteral("music") : QStringLiteral("effect");
                const auto view = soundCueView(draft, *cue);
                reference["sound"] = QJsonObject::fromVariantMap(view);
                if (view.value("targetMissing").toBool())
                    issue(clip.id, "sound_target_missing", QStringLiteral("声音条目的原场次或镜头已不存在。"));
                if (!cue->language.isEmpty() && cue->language != found->language)
                    issue(clip.id, "language_changed", QStringLiteral("原声音条目语言与剪辑语言不同。"));
                for (const auto& audio : cue->candidates) if (audio.id == clip.candidateId) {
                    candidate = &audio;
                    if (QJsonObject::fromVariantMap(audio.directionSnapshot) != QJsonObject::fromVariantMap(soundDirectionSnapshot(*cue)))
                        issue(clip.id, "sound_changed", QStringLiteral("声音创作要求已变化，原候选需要复核。"));
                }
            }
        }
        if (!clip.candidateId.isEmpty() && !candidate)
            issue(clip.id, "candidate_missing", QStringLiteral("原音频候选关系不存在，保留剪辑中的原件来源。"));
        if (candidate) {
            if (candidate->assetId != clip.source.assetId) return fail(error, QStringLiteral("音频候选与剪辑原件身份不一致。"));
            if (candidate->format.sampleRate != clip.sourceSampleRate || candidate->format.frameCount != clip.sourceSampleCount)
                return fail(error, QStringLiteral("音频候选登记的实际采样范围与剪辑来源不一致。"));
            if (candidate->status != "accepted") issue(clip.id, "candidate_not_adopted", QStringLiteral("该候选当前未被采用，剪辑仍保留原选取。"));
            if (candidate->rightsStatus != "authorized") issue(clip.id, "candidate_rights", QStringLiteral("录音候选的使用授权需要复核。"));
            if (!clip.soundCueId.isEmpty()) {
                const auto* cue = findSoundCue(draft, clip.soundCueId);
                if (cue && cue->duckForDialogue) result.duckedClipIds.insert(clip.id);
            }
        }
        const auto warnings = voiceAuthorizationWarnings(draft, clip.source.assetId, purpose);
        reference["authorizationWarnings"] = QJsonArray::fromVariantList(warnings);
        for (const auto& warning : warnings)
            issue(clip.id, "voice_authorization", warning.toMap().value("message").toString());
        references.append(reference);
    }
    // 显式复用的外部字幕也参与上下文摘要，来源变化须使准备中的对照失效。
    QSet<QString> linkedSubtitles;
    for (const auto& link : found->subtitleBindings) linkedSubtitles.insert(link.trackId);
    for (const auto& track : draft.subtitleTracks)
        if (linkedSubtitles.contains(track.id) || (track.episodeId == found->episodeId && track.language.compare(found->language, Qt::CaseInsensitive) == 0))
            subtitles.append(QJsonObject::fromVariantMap(subtitleTrackMap(track)));
    for (const auto& authorization : draft.voiceAuthorizations) {
        bool used = false;
        for (const auto& link : authorization.assetLinks) if (assetIds.contains(link.toMap().value("assetId").toString())) used = true;
        if (used) authorizations.append(QJsonObject::fromVariantMap(voiceAuthorizationMap(authorization)));
    }
    QList<const SequenceAudioClip*> audible;
    for (const auto& track : found->audioTracks) if (!track.muted)
        for (const auto& clip : track.clips) if (!clip.muted) audible.append(&clip);
    std::sort(audible.begin(), audible.end(), [](const auto* a, const auto* b) {
        return a->startSample == b->startSample ? a->id < b->id : a->startSample < b->startSample;
    });
    qint64 previousEnd = 0, dialogueEnd = 0;
    for (const auto* clip : audible) {
        // 重叠可能是有意混音，只提示定位试听；相邻的半开区间不算重叠。
        if (clip->startSample < previousEnd)
            issue(clip->id, "audio_overlap", QStringLiteral("声音片段与其他未静音片段重叠，请试听核对混合效果。"));
        const auto end = clip->startSample + sequenceAudioSampleCount(*clip);
        previousEnd = std::max(previousEnd, end);
        if (!clip->dialogueId.isEmpty()) {
            if (clip->startSample < dialogueEnd)
                issue(clip->id, "dialogue_overlap", QStringLiteral("此对白与另一段未静音对白同时播放，请核对说话人和清晰度。"));
            dialogueEnd = std::max(dialogueEnd, end);
        }
    }
    const QJsonObject context{{"sequence", QJsonDocument::fromJson(encoded).object()}, {"assets", assets},
        {"references", references}, {"subtitles", subtitles}, {"authorizations", authorizations}};
    result.contextDigest = QCryptographicHash::hash(QJsonDocument(context).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256);
    *output = std::move(result);
    return true;
}
} // 命名空间 sceneforge::project
