#include "projectcontroller.h"
#include "editsequenceformat.h"
#include "editsequencediff.h"
#include "editsequencestructure.h"
#include "sequencelocks.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* selected(const ProjectDraft& draft, const QVariantMap& baseline)
{
    const auto id = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == id) return &sequence;
    return nullptr;
}
bool settings(const QVariantMap& values, SequenceFormat* format)
{
    const QStringList keys{"channels", "height", "rateDenominator", "rateNumerator", "width"};
    if (values.keys() != keys) return false;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        bool ok = false; const auto number = it.value().toDouble(&ok);
        if (!ok || it.value().metaType().id() == QMetaType::Bool || !std::isfinite(number)
            || number < 1 || number > 240240 || std::floor(number) != number) return false;
    }
    *format = {values.value("width").toInt(), values.value("height").toInt(), values.value("channels").toInt(),
        {values.value("rateNumerator").toInt(), values.value("rateDenominator").toInt()}};
    return true;
}
QVariantMap failure(const QString& error) { return {{"ready", false}, {"error", error}}; }
}
QVariantMap ProjectController::previewEditSequenceFormat(const QVariantMap& baseline, const QVariantMap& values) const
{
    ProjectInfo info; ProjectDraft draft; QString error; SequenceFormat format;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return failure(error);
    const auto* original = selected(draft, baseline);
    if (!original || !settings(values, &format)) return failure(QStringLiteral("规格字段不完整或不是有效整数。"));
    EditSequenceDraft candidate; QStringList notices;
    if (!planSequenceFormat(*original, format, &candidate, &notices, &error)
        || !validateSequenceLockedEdit(*original, candidate, &error)) return failure(error);
    QVariantList sources;
    const auto name = [&](const QString& id) {
        for (const auto& asset : draft.mediaAssets) if (asset.id == id) return asset.sourceName;
        return QStringLiteral("来源登记缺失");
    };
    for (const auto& track : candidate.videoTracks) for (const auto& clip : track.clips)
        sources.append(QVariantMap{{"clipId", clip.id}, {"label", track.name + QStringLiteral(" · ") + name(clip.source.assetId)},
            {"description", QStringLiteral("素材 %1/%2 → 版本 %3/%4 帧/秒；占用 %5 帧。素材画面尺寸尚未在规格窗口核验。")
                .arg(clip.sourceRate.numerator).arg(clip.sourceRate.denominator)
                .arg(candidate.frameRate.numerator).arg(candidate.frameRate.denominator).arg(sequenceVideoFrameCount(clip, candidate.frameRate))}});
    for (const auto& track : candidate.audioTracks) for (const auto& clip : track.clips)
        sources.append(QVariantMap{{"clipId", clip.id}, {"label", track.name + QStringLiteral(" · ") + name(clip.source.assetId)},
            {"description", QStringLiteral("素材 %1 Hz → 版本 48000 Hz、%2 声道。素材声道数尚未在规格窗口核验。")
                .arg(clip.sourceSampleRate).arg(candidate.channels)}});
    for (const auto& track : candidate.graphicTracks) for (const auto& clip : track.clips) if (clip.image)
        sources.append(QVariantMap{{"clipId", clip.id}, {"label", track.name + QStringLiteral(" · ") + clip.name},
            {"description", QStringLiteral("静态图片按版本时间显示，框内等比居中并保留透明度。原图尺寸、方向及色彩尚未在规格窗口核验。")}});
    const int divisor = std::gcd(candidate.width, candidate.height);
    const QVariantMap target{{"width", candidate.width}, {"height", candidate.height}, {"channels", candidate.channels},
        {"rateNumerator", candidate.frameRate.numerator}, {"rateDenominator", candidate.frameRate.denominator}};
    return {{"ready", true}, {"target", target}, {"changes", compareSequenceContents(*original, candidate)}, {"notices", notices},
        {"sources", sources}, {"aspect", QStringLiteral("%1:%2").arg(candidate.width / divisor).arg(candidate.height / divisor)}};
}
bool ProjectController::changeEditSequenceFormat(const QVariantMap& baseline, const QVariantMap& values, bool confirmed)
{
    if (!confirmed) { setError(QStringLiteral("请先预览规格变化并确认。")); return false; }
    ProjectInfo info; ProjectDraft draft; QString error; SequenceFormat format;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    const auto* original = selected(draft, baseline);
    if (!original || !settings(values, &format)) { setError(QStringLiteral("规格字段不完整或不是有效整数。")); return false; }
    EditSequenceDraft candidate; QStringList notices;
    if (!planSequenceFormat(*original, format, &candidate, &notices, &error)) { setError(error); return false; }
    return commitEditSequence(baseline, std::move(candidate), QStringLiteral("已保存本版本规格。可撤销；其他版本及素材原件保持不变。"));
}
QString ProjectController::copyEditSequenceWithFormat(const QVariantMap& baseline, const QString& name,
                                                      const QVariantMap& values, bool confirmed)
{
    if (!confirmed) { setError(QStringLiteral("请先预览画幅变化并确认建立独立副本。")); return {}; }
    ProjectInfo info; ProjectDraft draft; QString error; SequenceFormat format;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return {}; }
    const auto* source = selected(draft, baseline);
    if (!source || !settings(values, &format)) { setError(QStringLiteral("画幅副本的规格字段无效。")); return {}; }
    EditSequenceDraft fork, candidate; QStringList notices;
    if (!forkEditSequenceVersion(*source, name.trimmed(), &fork, &error)
        || !planSequenceFormat(fork, format, &candidate, &notices, &error)) { setError(error); return {}; }
    const auto versionId = candidate.versionId;
    draft.editSequences.append(std::move(candidate));
    if (!commitAudioDraft(std::move(draft), QStringLiteral("已建立独立画幅副本。请预览主体、字幕和图卡，再按片段调整构图。"))) return {};
    return versionId;
}
QVariantMap ProjectController::editSequenceTiming(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return failure(error);
    const auto* sequence = selected(draft, baseline);
    if (!sequence) return failure(QStringLiteral("请先选择剪辑版本。"));
    const media::FrameTime clock(sequence->frameRate); QVariantMap lengths, audioLengths; qint64 endSample = 0;
    for (const auto& track : sequence->graphicTracks) for (const auto& clip : track.clips)
        endSample = std::max<qint64>(endSample, clock.sampleAt(media::frameAtBoundary(clip.end, sequence->frameRate), 48000));
    for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips) {
        const auto length = sequenceVideoFrameCount(clip, sequence->frameRate); lengths.insert(clip.id, length);
        endSample = std::max<qint64>(endSample, clock.sampleAt(clip.startFrame + length, 48000));
    }
    for (const auto& track : sequence->audioTracks) for (const auto& clip : track.clips) {
        const auto count = sequenceAudioSampleCount(clip); audioLengths.insert(clip.id, count);
        endSample = std::max<qint64>(endSample, clip.startSample + count);
    }
    return {{"ready", true}, {"videoLengths", lengths}, {"audioLengths", audioLengths}, {"endSample", endSample}};
}
} // 命名空间 sceneforge::project
