#include "sequenceformatsources.h"
#include "stillimage.h"
#include "mediacompatibility.h"
#include <QMap>
#include <numeric>

namespace sceneforge::media {
namespace {
QString aspect(qint64 width, qint64 height)
{
    const auto divisor = std::gcd(width, height);
    return QStringLiteral("%1:%2").arg(width / divisor).arg(height / divisor);
}
}
bool describeSequenceFormatSources(const project::SequenceInputPlan& plan, const SequenceDecodedMedia& decoded,
    const project::SequenceFormat& target, QVariantList* rows, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!rows || decoded.contextDigest != plan.contextDigest || target.width < 16 || target.height < 16
        || (target.channels != 1 && target.channels != 2)) return fail(QStringLiteral("规格对照与本次核验上下文不一致。"));
    QMap<QPair<QString, int>, const DecodedStreamProbe*> probes;
    for (const auto& item : decoded.sources) probes.insert({item.assetId, item.probe.streamIndex}, &item.probe);
    QMap<QString, QString> names;
    for (const auto& asset : plan.assets) names.insert(asset.id, asset.sourceName);
    QVariantList result;
    const auto append = [&](const auto& track, const auto& clip, const QString& type) {
        const auto* probe = probes.value({clip.source.assetId, clip.source.streamIndex}, nullptr);
        if (!probe || probe->revisionId != clip.source.probeRevisionId || probe->sha256 != clip.source.sha256
            || probe->mediaType != type) return false;
        QStringList notes; QVariantMap facts;
        if (type == "video") {
            const auto video = probe->attributes.value("video").toObject();
            const auto sarN = video.value("aspectNumerator").toInt(), sarD = video.value("aspectDenominator").toInt();
            notes.append(QStringLiteral("实际画面 %1×%2 → 版本 %3×%4；帧率 %5/%6 → %7/%8 帧/秒。")
                .arg(probe->width).arg(probe->height).arg(target.width).arg(target.height)
                .arg(probe->frameRate.numerator).arg(probe->frameRate.denominator)
                .arg(target.frameRate.numerator).arg(target.frameRate.denominator));
            facts = {{"width", probe->width}, {"height", probe->height}, {"rateNumerator", probe->frameRate.numerator},
                {"rateDenominator", probe->frameRate.denominator}, {"pixelAspectNumerator", sarN}, {"pixelAspectDenominator", sarD}};
            if (sarN <= 0 || sarD <= 0) notes.append(QStringLiteral("素材像素比例未知，不能确定显示画幅。"));
            else {
                const qint64 sourceWidth = qint64(probe->width) * sarN, sourceHeight = qint64(probe->height) * sarD;
                notes.append(QStringLiteral("实际显示画幅 %1 → %2。%3").arg(aspect(sourceWidth, sourceHeight), aspect(target.width, target.height),
                    sourceWidth * target.height == sourceHeight * target.width ? QStringLiteral("画幅一致。")
                    : QStringLiteral("按比例适配并留边，不自动裁切主体。")));
                if (target.width > probe->width || target.height > probe->height)
                    notes.append(QStringLiteral("目标尺寸更大不代表细节增加，适配后请检查清晰度。"));
            }
            if (probe->frameRate != target.frameRate) notes.append(QStringLiteral("按实际时间重复或抽取源帧；未进行运动插值，需检查运动流畅度。"));
        } else {
            facts = {{"sampleRate", probe->sampleRate}, {"channels", probe->channels}};
            notes.append(QStringLiteral("实际声音 %1 Hz、%2 声道 → 版本 48000 Hz、%3 声道。")
                .arg(probe->sampleRate).arg(probe->channels).arg(target.channels));
            if (probe->sampleRate != 48000) notes.append(QStringLiteral("混音时重采样至 48000 Hz，保留实际时长；请核对听感。"));
            if (probe->channels == 2 && target.channels == 1) notes.append(QStringLiteral("左右各取一半相加，反相声音可能抵消。"));
            if (probe->channels == 1 && target.channels == 2) notes.append(QStringLiteral("单声道在左右同声播放，不自动产生空间声场。"));
        }
        const auto support = describeMediaCompatibility(*probe, target);
        notes.append(QStringLiteral("当前剪辑支持状态：%1。%2").arg(support.value("statusLabel").toString(), support.value("description").toString()));
        result.append(QVariantMap{{"clipId", clip.id}, {"assetId", clip.source.assetId}, {"streamIndex", probe->streamIndex}, {"support", support},
            {"probeRevisionId", probe->revisionId}, {"mediaType", type}, {"facts", facts},
            {"label", track.name + QStringLiteral(" · ") + names.value(clip.source.assetId)}, {"description", notes.join('\n')}});
        return true;
    };
    for (const auto& track : plan.sequence.videoTracks) for (const auto& clip : track.clips)
        if (!append(track, clip, "video")) return fail(QStringLiteral("画面片段缺少本次实际核验结果。"));
    for (const auto& track : plan.sequence.audioTracks) for (const auto& clip : track.clips)
        if (!append(track, clip, "audio")) return fail(QStringLiteral("声音片段缺少本次实际核验结果。"));
    *rows = std::move(result); return true;
}
bool describeSequenceImageSources(const SequenceAssetSnapshot& snapshot, const project::SequenceFormat& target,
    const std::atomic_bool& cancelled, QVariantList* rows, QString* error)
{
    if (!rows || !snapshot.isPrepared()) { if (error) *error = QStringLiteral("图片规格核验上下文无效。"); return false; }
    QVariantList result = *rows; QMap<QString, StillImageFacts> facts;
    for (const auto& track : snapshot.plan().sequence.graphicTracks) for (const auto& clip : track.clips) if (clip.image) {
        const auto& source = *clip.image; const auto key = source.assetId + (source.allowUntaggedSRgb ? "/assumed" : "/tagged");
        if (!facts.contains(key)) {
            StillImageFrame image;
            if (!decodeStillImage(snapshot.imagePath(source.assetId), source.sha256, source.allowUntaggedSRgb, QSize(320, 320), cancelled, &image, error)) return false;
            facts.insert(key, image.facts);
        }
        const auto& actual = facts[key];
        result.append(QVariantMap{{"clipId", clip.id}, {"assetId", source.assetId}, {"mediaType", "image"},
            {"label", track.name + QStringLiteral(" · ") + clip.name},
            {"facts", QVariantMap{{"width", actual.orientedSize.width()}, {"height", actual.orientedSize.height()}, {"colorAssumed", actual.colorAssumed},
                {"sourceColor", actual.sourceColor}, {"orientation", actual.orientation}, {"hasAlpha", actual.hasAlpha}}},
            {"description", QStringLiteral("原图 %1×%2，应用文件方向后 %3×%4；版本 %5×%6。\n色彩：%7 → sRGB 预览。\n在片段框内等比居中，保留透明度，不自动裁切；放大不增加原图细节。静态图片的显示区间由剪辑设置，无素材帧率。")
                .arg(actual.encodedSize.width()).arg(actual.encodedSize.height()).arg(actual.orientedSize.width()).arg(actual.orientedSize.height())
                .arg(target.width).arg(target.height).arg(actual.sourceColor)}});
    }
    if (cancelled.load()) { if (error) *error = QStringLiteral("图片规格核验已取消。"); return false; }
    *rows = std::move(result); return true;
}
} // 命名空间 sceneforge::media
