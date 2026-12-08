#include "sequenceorigins.h"
#include "sequencesubtitles.h"
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <algorithm>

namespace sceneforge::project {
namespace {
template<class T> const T* find(const QList<T>& items, const QString& id)
{
    const auto at = std::find_if(items.cbegin(), items.cend(), [&](const auto& item) { return item.id == id; });
    return at == items.cend() ? nullptr : &*at;
}
QString moved(const QString& owner, const QString& original)
{ return owner == original ? QString{} : QStringLiteral("来源位于其他分集，打开时将切换到当前所属分集。"); }
QString displayValue(const QString& value)
{
    // 面向创作者显示登记含义；未知值保留原文，不能将未知授权或来源补成已知。
    static const QHash<QString, QString> labels{
        {"video", QStringLiteral("视频")}, {"audio", QStringLiteral("声音")}, {"image", QStringLiteral("图像")},
        {"imported", QStringLiteral("导入")}, {"generated", QStringLiteral("生成")},
        {"unknown", QStringLiteral("待确认")}, {"pending", QStringLiteral("正在确认")},
        {"authorized", QStringLiteral("已获授权")}, {"restricted", QStringLiteral("有限制")}, {"unusable", QStringLiteral("不可使用")},
        {"owned", QStringLiteral("自有")}, {"licensed", QStringLiteral("已获授权")}, {"archived", QStringLiteral("已归档")},
        {"candidate", QStringLiteral("备选")}, {"accepted", QStringLiteral("已采用")}, {"rejected", QStringLiteral("已拒绝")},
        {"music", QStringLiteral("音乐")}, {"ambience", QStringLiteral("环境声")}, {"effect", QStringLiteral("音效")}};
    return labels.value(value, value);
}
class Origins {
public:
    Origins(const ProjectDraft& draft, const EditSequenceDraft& sequence) : draft(draft), sequence(sequence) {}
    const ProjectDraft& draft;
    const EditSequenceDraft& sequence;
    QVariantList entries;
    QSet<QString> seen;
    void add(const QString& kind, const QString& id, const QString& title, const QString& text, bool available,
             const QString& episode = {}, const QString& version = {}, const QString& parent = {}, const QString& warning = {}) {
        if (id.isEmpty()) return;
        const auto key = kind + '/' + episode + '/' + version + '/' + parent + '/' + id;
        if (seen.contains(key)) return;
        seen.insert(key);
        entries.append(QVariantMap{{"key", key}, {"kind", kind}, {"id", id}, {"title", title}, {"text", text},
            {"available", available}, {"episodeId", episode}, {"versionId", version}, {"parentId", parent},
            {"warning", available ? warning : QStringLiteral("原身份的来源已不存在或关系无法核实；未匹配同名内容。")}});
    }
    void bible(const QString& id) {
        const auto* item = find(draft.bibleItems, id);
        add("bible", id, item ? item->name : QStringLiteral("原设定缺失"), item ? item->description : QString{}, item);
    }
    void scene(const QString& id) {
        if (id.isEmpty()) return;
        for (const auto& episode : draft.episodes) if (const auto* item = find(episode.scenes, id)) {
            add("scene", id, item->title, QStringLiteral("%1\n目的：%2\n冲突／转折：%3")
                .arg(episode.title, item->goal, item->conflictOrTurn), true, episode.id, {}, {}, moved(episode.id, sequence.episodeId));
            for (const auto& bibleId : item->bibleItemIds) bible(bibleId);
            return;
        }
        add("scene", id, QStringLiteral("原场次缺失"), {}, false);
    }
    void block(const QString& episodeId, const QString& id, const QString& versionId = {}, const QString& recorded = {}) {
        if (id.isEmpty()) return;
        const auto* episode = find(draft.episodes, episodeId);
        const ScriptVersionDraft* version = episode && !versionId.isEmpty() ? find(episode->scriptVersions, versionId) : nullptr;
        const auto* item = !episode ? nullptr : versionId.isEmpty() ? find(episode->scriptBlocks, id)
            : version ? find(version->blocks, id) : nullptr;
        const auto label = versionId.isEmpty() ? QStringLiteral("当前剧本") : version ? version->language + QStringLiteral("版本") : QStringLiteral("原剧本版本缺失");
        QString details = item ? QStringLiteral("%1\n%2").arg(label, item->text) : QStringLiteral("原段落缺失。");
        if (!recorded.isEmpty()) details += QStringLiteral("\n\n对白保存的来源原文：\n") + recorded;
        add("script", id, item ? QStringLiteral("%1 · 第 %2 段").arg(label).arg(item->sortOrder + 1) : QStringLiteral("原剧本段落缺失"),
            details, item, episodeId, versionId, {}, item && !recorded.isEmpty() && item->text != recorded
                ? QStringLiteral("当前段落与对白保存的来源原文不同，请复核。") : moved(episodeId, sequence.episodeId));
    }
    void shot(const QString& id, const QString& assetId = {}) {
        if (id.isEmpty()) return;
        for (const auto& episode : draft.episodes) if (const auto* item = find(episode.shots, id)) {
            QString warning = moved(episode.id, sequence.episodeId);
            if (!assetId.isEmpty() && std::none_of(item->mediaAssets.cbegin(), item->mediaAssets.cend(), [&](const auto& link) { return link.assetId == assetId; }))
                warning += QStringLiteral(" 镜头当前未关联剪辑使用的原素材，剪辑不会自动替换来源。");
            add("shot", id, item->title, episode.title + '\n' + item->description, true, episode.id, {}, {}, warning.trimmed());
            scene(item->sceneId);
            for (const auto& blockId : item->scriptBlockIds) block(episode.id, blockId);
            for (const auto& bibleId : item->bibleItemIds) bible(bibleId);
            return;
        }
        add("shot", id, QStringLiteral("原镜头缺失"), {}, false);
    }
    void asset(const SequenceSource& source, const QString& type) {
        const auto* item = find(draft.mediaAssets, source.assetId);
        QString details = QStringLiteral("剪辑记录摘要：%1\n探测修订：%2\n媒体流：%3")
            .arg(source.sha256, source.probeRevisionId).arg(source.streamIndex);
        QString warning;
        if (item) {
            details += QStringLiteral("\n当前登记：%1\n类型：%2\n格式：%3\n文件大小：%4 字节\n当前摘要：%5\n作品内相对路径：%6\n来源：%7\n授权登记：%8")
                .arg(item->sourceName, displayValue(item->mediaType), item->format).arg(item->fileSize)
                .arg(item->sha256, item->relativePath, displayValue(item->sourceType), displayValue(item->rightsStatus));
            if (item->mediaType != type || item->sha256 != source.sha256) warning = QStringLiteral("当前登记的类型或摘要与剪辑记录不一致，需核对原件。");
        }
        details += QStringLiteral("\n这里只读展示登记；未检查文件是否存在、字节是否一致或能否播放。实际预览会另行核验。");
        add("asset", source.assetId, item ? item->sourceName : QStringLiteral("原素材登记缺失"), details, item, {}, {}, {}, warning);
    }
    void audio(const SequenceAudioClip& clip) {
        asset(clip.source, "audio");
        if (!clip.dialogueId.isEmpty()) {
            const auto* line = findDialogueLine(draft, clip.dialogueId);
            const auto* candidate = line ? find(line->audioCandidates, clip.candidateId) : nullptr;
            add("dialogue", clip.dialogueId, line ? (line->speakerKind == "narration" ? QStringLiteral("旁白") : QStringLiteral("对白")) : QStringLiteral("原对白缺失"),
                line ? line->text : QString{}, line, line ? line->episodeId : QString{}, {}, {}, line ? moved(line->episodeId, sequence.episodeId) : QString{});
            addCandidate(clip, candidate, "dialogueCandidate", line ? line->episodeId : QString{}, clip.dialogueId,
                candidate && QJsonObject::fromVariantMap(candidate->inputSnapshot) != QJsonObject::fromVariantMap(dialogueAudioInput(draft, *line))
                    ? QStringLiteral("对白或声音要求与录音生成时的依据不同，需要复核。") : QString{});
            if (line) {
                const auto view = dialogueLineView(draft, *line);
                block(line->episodeId, line->sourceBlockId, line->sourceVersionId, line->sourceText);
                scene(line->sceneId); bible(line->characterId);
                if (candidate) shot(candidate->shotId);
                if (!line->originalLineId.isEmpty()) {
                    const auto* original = findDialogueLine(draft, line->originalLineId);
                    add("dialogue", line->originalLineId, QStringLiteral("翻译来源对白"), original ? original->text : line->originalText,
                        original, original ? original->episodeId : QString{}, {}, {}, view.value("translationStale").toBool() ? QStringLiteral("原对白已变化，译文需要复核。") : QString{});
                }
            }
        } else if (!clip.soundCueId.isEmpty()) {
            const auto* cue = findSoundCue(draft, clip.soundCueId);
            const auto* candidate = cue ? find(cue->candidates, clip.candidateId) : nullptr;
            add("sound", clip.soundCueId, cue ? cue->title : QStringLiteral("原声音条目缺失"),
                cue ? QStringLiteral("类别：%1\n用途：%2").arg(displayValue(cue->category), cue->directions.value("usage").toString()) : QString{},
                cue, cue ? cue->episodeId : QString{}, {}, {}, cue ? moved(cue->episodeId, sequence.episodeId) : QString{});
            addCandidate(clip, candidate, "soundCandidate", cue ? cue->episodeId : QString{}, clip.soundCueId,
                candidate && QJsonObject::fromVariantMap(candidate->directionSnapshot) != QJsonObject::fromVariantMap(soundDirectionSnapshot(*cue))
                    ? QStringLiteral("声音要求与候选记录的依据不同，需要复核。") : QString{});
            if (cue) { scene(cue->sceneId); shot(cue->shotId); }
        }
    }
    void addCandidate(const SequenceAudioClip& clip, const AudioClipDraft* candidate, const QString& kind,
                      const QString& episode, const QString& parent, const QString& changed) {
        QString warning = changed;
        if (candidate && candidate->assetId != clip.source.assetId) warning += QStringLiteral(" 候选当前素材与剪辑原件不同，未替换剪辑。");
        if (candidate && candidate->status != "accepted") warning += QStringLiteral(" 原候选当前不是已采用状态。");
        if (candidate && (candidate->firstFrame != clip.sourceIn || candidate->endFrame != clip.sourceOut
            || candidate->format.sampleRate != clip.sourceSampleRate)) warning += QStringLiteral(" 候选当前源区间与剪辑所用区间不同。");
        add(kind, clip.candidateId, candidate ? candidate->title : QStringLiteral("原录音候选缺失"),
            candidate ? QStringLiteral("%1\n来源：%2\n授权记录：%3\n%4\n候选源采样区间：[%5, %6)\n剪辑源采样区间：[%7, %8)")
                .arg(displayValue(candidate->status), candidate->sourceDescription, displayValue(candidate->rightsStatus), candidate->rightsEvidence)
                .arg(candidate->firstFrame).arg(candidate->endFrame).arg(clip.sourceIn).arg(clip.sourceOut) : QString{},
            candidate, episode, {}, parent, warning.trimmed());
    }
};
}
QVariantMap sequenceContentOrigins(const ProjectDraft& draft, const EditSequenceDraft& sequence, const QString& contentId)
{
    Origins result(draft, sequence); QString label;
    bool found = false;
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) if (clip.id == contentId) {
        found = true; label = track.name + QStringLiteral(" · 画面片段"); result.asset(clip.source, "video"); result.shot(clip.shotId, clip.source.assetId);
    }
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) if (clip.id == contentId) {
        found = true; label = track.name + QStringLiteral(" · 声音片段"); result.audio(clip);
    }
    for (const auto& link : sequence.subtitleBindings) if (link.id == contentId) {
        found = true; label = QStringLiteral("字幕关联"); const auto* track = find(draft.subtitleTracks, link.trackId);
        QStringList text;
        if (track) for (const auto& segment : track->segments)
            if (segment.startMilliseconds < link.sourceOutMilliseconds && segment.endMilliseconds > link.sourceInMilliseconds)
                text.append(QStringLiteral("%1–%2 毫秒：%3").arg(segment.startMilliseconds).arg(segment.endMilliseconds).arg(segment.text));
        if (track) text.prepend(QStringLiteral("来源语言：%1\n%2").arg(track->language, moved(track->episodeId, sequence.episodeId)));
        result.add("subtitle", link.trackId, QStringLiteral("原字幕轨"), text.join('\n'), track, track ? track->episodeId : QString{}, {}, {},
            track && (!sequenceSubtitleOriginMatches(sequence, link, *track) || track->revisionId != link.trackRevisionId || sequenceTimelineDigest(sequence) != link.timelineDigest)
                ? QStringLiteral("字幕来源修订或剪辑映射已变化，需要重新复核关联。") : QString{});
        if (track) result.shot(track->shotId);
    }
    for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips) if (clip.id == contentId) {
        found = true; label = clip.name;
        if (clip.image) {
            const auto& source = *clip.image; const VisualReferenceDraft* ref = nullptr; QString owner; QVariantMap asset;
            for (const auto& episode : draft.episodes) for (const auto& item : episode.visualReferences) if (item.id == source.referenceId) { ref = &item; owner = episode.id; }
            if (ref) for (const auto& value : ref->assets) if (value.toMap()["id"] == source.assetId) asset = value.toMap();
            QString warning = moved(owner, sequence.episodeId);
            if (asset.isEmpty()) warning += QStringLiteral(" 原图片记录已缺失。");
            else if (asset["sha256"] != source.sha256) warning += QStringLiteral(" 图片登记摘要已变化，剪辑仍保留原摘要。");
            if (!asset.isEmpty() && asset["status"] != "accepted") warning += QStringLiteral(" 此图片当前不是已采用候选。");
            if (!asset.isEmpty() && asset["rightsStatus"] == "unknown") warning += QStringLiteral(" 使用权利待确认。");
            result.add("visual", source.referenceId, ref ? ref->title : QStringLiteral("原视觉参考缺失"),
                QStringLiteral("%1\n剪辑图片身份：%2\n剪辑摘要：%3\n来源：%4\n选择状态：%5\n授权：%6\n%7\n登记路径：%8\n这里只展示登记，未核验原文件。")
                    .arg(ref ? ref->description : QString{}, source.assetId, source.sha256, asset["source"].toString(),
                        displayValue(asset["status"].toString()), displayValue(asset["rightsStatus"].toString()), asset["rightsNote"].toString(), asset["path"].toString()),
                ref && !asset.isEmpty(), owner, {}, source.assetId, warning.trimmed());
            if (ref) { result.scene(ref->sceneId); for (const auto& id : ref->shotIds) result.shot(id); for (const auto& id : ref->bibleItemIds) result.bible(id); }
            continue;
        }
        result.entries.append(QVariantMap{{"key", "graphic/" + clip.id}, {"kind", "graphic"}, {"id", clip.id},
            {"title", clip.name}, {"text", QStringLiteral("在剪辑版本中创建的标题或形状，没有外部媒体原件。字体仍需在当前设备可用。")},
            {"available", false}, {"warning", QStringLiteral("可在图形轨中编辑内容，通过版本历史查看变化。")}});
    }
    if (!found) return {{"ready", false}, {"error", QStringLiteral("该剪辑内容已不存在，请重新读取版本。")}};
    return {{"ready", true}, {"contentId", contentId}, {"label", label}, {"entries", result.entries}};
}
} // 命名空间 sceneforge::project
