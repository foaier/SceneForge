#include "sequenceexportplan.h"
#include "frameratemapping.h"
#include "frameboundary.h"
#include "sequencepicture.h"
#include <algorithm>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message)
{ if (error) *error = message; return false; }

QSize encodedSize(QSize renderSize)
{ return {(renderSize.width() + 1) & ~1, (renderSize.height() + 1) & ~1}; }

qint64 sequenceContentSamples(const project::EditSequenceDraft& sequence, qint64* frameCount)
{
    const FrameTime clock(sequence.frameRate);
    qint64 samples = 0, frames = 0;
    for (const auto& binding : sequence.subtitleBindings) {
        const auto end = binding.startSample + (binding.sourceOutMilliseconds - binding.sourceInMilliseconds) * 48;
        samples = std::max(samples, end);
        frames = std::max(frames, clock.frameAtSample(end - 1, 48000) + 1);
    }
    for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips) {
        const auto end = frameAtBoundary(clip.end, sequence.frameRate);
        frames = std::max(frames, end);
        samples = std::max(samples, clock.sampleAt(end, 48000));
    }
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) {
        const auto end = clip.startFrame + project::sequenceVideoFrameCount(clip, sequence.frameRate);
        frames = std::max(frames, end);
        samples = std::max(samples, clock.sampleAt(end, 48000));
    }
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) {
        const auto end = clip.startSample + project::sequenceAudioSampleCount(clip);
        frames = std::max(frames, clock.frameAtSample(end - 1, 48000) + 1);
        samples = std::max(samples, end);
    }
    *frameCount = frames;
    return samples;
}
}

QList<FrameRate> sequenceExportFrameRateChoices(FrameRate sourceRate)
{
    QList<FrameRate> result;
    const auto append = [&](FrameRate value) {
        try {
            const auto normalized = FrameTime(value).rate();
            if (!result.contains(normalized)) result.append(normalized);
        } catch (...) { }
    };
    if (sourceRate.numerator <= 60 * sourceRate.denominator) append(sourceRate);
    for (const auto rate : {FrameRate{24000, 1001}, FrameRate{24, 1}, FrameRate{25, 1},
            FrameRate{30000, 1001}, FrameRate{30, 1}, FrameRate{50, 1},
            FrameRate{60000, 1001}, FrameRate{60, 1}}) append(rate);
    return result;
}

bool makeSequenceExportPlan(const project::EditSequenceDraft& sequence,
    const SequenceExportOptions& options, SequenceExportPlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || !project::validateEditSequence(sequence, error)) return false;
    if (options.fileMetadata.toUtf8().size() > 65536 || options.visibleLabel.size() > 80
        || (options.labelPosition != "top" && options.labelPosition != "bottom"))
        return fail(error, QStringLiteral("来源标识文字、文件内信息或位置无效。"));
    if (options.profile != QStringLiteral("mp4_h264") && options.profile != QStringLiteral("prores_422_hq")
        && options.profile != QStringLiteral("dnxhr_hqx"))
        return fail(error, QStringLiteral("请选择 MP4/H.264、ProRes 422 HQ 或 DNxHR HQX 输出。"));
    if (options.maximumDimension != 720 && options.maximumDimension != 1080 && options.maximumDimension != 1440 && options.maximumDimension != 1920
        && options.maximumDimension != 2160 && options.maximumDimension != 3840)
        return fail(error, QStringLiteral("请选择 720、1080、1440、1920、2160 或 3840 像素的输出长边。"));
    FrameRate outputRate;
    try { outputRate = FrameTime(options.frameRate).rate(); }
    catch (...) { return fail(error, QStringLiteral("输出帧率不受当前精确时间范围支持。")); }
    if (!sequenceExportFrameRateChoices(sequence.frameRate).contains(outputRate))
        return fail(error, QStringLiteral("输出帧率必须跟随剪辑，或选择受支持的 23.976／24／25／29.97／30／50／59.94／60 帧/秒。"));
    if ((options.audioChannels != 1 && options.audioChannels != 2)
        || options.videoBitrate < 500000 || options.videoBitrate > 50000000)
        return fail(error, QStringLiteral("输出声道数或视频码率超出当前支持范围。"));

    qint64 frameCount = 0;
    const auto contentSamples = sequenceContentSamples(sequence, &frameCount);
    if (frameCount <= 0 || frameCount > 86400LL * 240 || contentSamples <= 0)
        return fail(error, QStringLiteral("剪辑没有可输出的内容或超出 24 小时上限。"));
    if (contentSamples > FrameTime(sequence.frameRate).sampleAt(frameCount, 48000))
        return fail(error, QStringLiteral("声音末端无法与视频帧边界对齐，请先检查剪辑范围。"));

    SequenceExportPlan plan;
    plan.profile = options.profile;
    plan.renderSize = scaledSequenceDisplaySize({sequence.width, sequence.height}, options.maximumDimension);
    if (plan.renderSize.isEmpty()) return fail(error, QStringLiteral("输出画幅或尺寸无效。"));
    plan.encodedSize = encodedSize(plan.renderSize);
    if (options.profile == QStringLiteral("dnxhr_hqx")
        && (plan.encodedSize.width() < 256 || plan.encodedSize.height() < 120))
        return fail(error, QStringLiteral("DNxHR HQX 要求画面至少 256 × 120 像素，请提高剪辑或输出尺寸。"));
    if (plan.encodedSize.width() > 3840 || plan.encodedSize.height() > 3840
        || qint64(plan.encodedSize.width()) * plan.encodedSize.height() > 3840LL * 2160)
        return fail(error, QStringLiteral("当前成片导出最高支持 UHD 像素数量；请选择不超过 2160p 的规格。"));

    try {
        plan.frameRate = outputRate;
        plan.outputFrameCount = mapFramePosition(frameCount, sequence.frameRate, plan.frameRate, FrameRounding::Up);
        plan.audioSampleCount = FrameTime(sequence.frameRate).sampleAt(frameCount, 48000);
    } catch (...) { return fail(error, QStringLiteral("输出的精确帧率或声音边界超出 24 小时范围。")); }
    if (plan.outputFrameCount <= 0 || plan.outputFrameCount > 86400LL * 60)
        return fail(error, QStringLiteral("当前 MP4 输出帧率范围上限为每秒 60 帧。"));
    if (plan.audioSampleCount <= 0 || plan.audioSampleCount > maximumSequenceExportAudioBytes / (sequence.channels * 4))
        return fail(error, QStringLiteral("输出声音暂存超过 2 GiB；请缩短成片区间或使用单声道版本。"));
    plan.audioBytes = plan.audioSampleCount * sequence.channels * 4;
    plan.sourceFrameCount = frameCount;
    plan.sourceAudioChannels = sequence.channels;
    plan.outputAudioChannels = options.audioChannels;
    plan.videoBitrate = options.videoBitrate;

    if (plan.renderSize != QSize(sequence.width, sequence.height))
        plan.notices.append(QStringLiteral("输出将按版本画幅等比缩小至 %1×%2；不会裁切或增加原素材细节。")
            .arg(plan.renderSize.width()).arg(plan.renderSize.height()));
    if (plan.encodedSize != plan.renderSize)
        plan.notices.append(QStringLiteral("H.264 4:2:0 要求偶数尺寸；成片在右侧或下侧补至 %1×%2，画幅由像素宽高比保持。")
            .arg(plan.encodedSize.width()).arg(plan.encodedSize.height()));
    if (plan.frameRate != sequence.frameRate)
        plan.notices.append(QStringLiteral("源帧将按时间重复或抽取以转换至 %1/%2 帧/秒，不生成运动插值帧。")
            .arg(plan.frameRate.numerator).arg(plan.frameRate.denominator));
    if (options.audioChannels == 1 && sequence.channels == 2)
        plan.notices.append(QStringLiteral("双声道按左右各 50% 合成为单声道；反相内容可能抵消，请试听对白和背景声。"));
    if (options.audioChannels == 2 && sequence.channels == 1)
        plan.notices.append(QStringLiteral("单声道将在左右同声输出，不产生新的空间信息。"));
    if (options.profile == QStringLiteral("mp4_h264"))
        plan.notices.append(QStringLiteral("成片格式 MP4；视频 H.264/OpenH264（目标码率 %1 kb/s）、声音 AAC 48 kHz。画面由 sRGB 显示空间转换为 Rec.709 输出。")
            .arg(options.videoBitrate / 1000));
    else {
        plan.notices.append(QStringLiteral("专业母版：MOV / %1，10 位 YUV 4:2:2、Rec.709；声音为 48 kHz 24 位 PCM。它保留当前合成结果，不恢复源素材细节或原生 HDR。")
            .arg(options.profile == QStringLiteral("prores_422_hq") ? QStringLiteral("Apple ProRes 422 HQ") : QStringLiteral("Avid DNxHR HQX")));
        plan.notices.append(QStringLiteral("母版通常明显大于 H.264 播放文件，适合后期交换；普通浏览器和播放器可能不支持，需要兼容的专业软件。当前单文件上限 8 GiB，超过上限会失败且不发布部分文件。"));
        const qint64 upperBytes = plan.outputFrameCount * qint64(plan.encodedSize.width()) * plan.encodedSize.height() * 4
            + plan.audioSampleCount * options.audioChannels * 3;
        plan.notices.append(QStringLiteral("按未压缩画面计算的容量参考上界约 %1 GiB；实际大小取决于内容、尺寸和帧率，并非承诺码率。")
            .arg(upperBytes / double(1024LL * 1024 * 1024), 0, 'f', 2));
    }
    *output = std::move(plan);
    return true;
}

qint64 sequenceExportSourceFrame(const SequenceExportPlan& plan, FrameRate sourceRate, qint64 outputFrame)
{
    if (outputFrame < 0 || outputFrame >= plan.outputFrameCount) return -1;
    const auto source = mapFramePosition(outputFrame, plan.frameRate, sourceRate, FrameRounding::Down);
    return std::min(plan.sourceFrameCount - 1, source);
}

QVariantMap sequenceExportPlanView(const SequenceExportPlan& plan, FrameRate sourceRate)
{
    QVariantList notices;
    for (const auto& notice : plan.notices) notices.append(notice);
    return {{"ready", true}, {"profile", plan.profile}, {"container", sequenceExportContainer(plan.profile)},
        {"videoCodec", plan.profile == "prores_422_hq" ? "Apple ProRes 422 HQ" : plan.profile == "dnxhr_hqx" ? "Avid DNxHR HQX" : "H.264 / OpenH264"},
        {"audioCodec", plan.profile == "mp4_h264" ? "AAC" : "PCM 24-bit"},
        {"renderWidth", plan.renderSize.width()}, {"renderHeight", plan.renderSize.height()},
        {"width", plan.encodedSize.width()}, {"height", plan.encodedSize.height()},
        {"frameRateNumerator", plan.frameRate.numerator}, {"frameRateDenominator", plan.frameRate.denominator},
        {"sourceFrameRateNumerator", sourceRate.numerator}, {"sourceFrameRateDenominator", sourceRate.denominator},
        {"sourceFrameCount", plan.sourceFrameCount}, {"frameCount", plan.outputFrameCount},
        {"audioSampleCount", plan.audioSampleCount}, {"audioSampleRate", 48000},
        {"sourceAudioChannels", plan.sourceAudioChannels}, {"audioChannels", plan.outputAudioChannels},
        {"audioBytes", plan.audioBytes}, {"videoBitrate", plan.videoBitrate}, {"notices", notices}};
}

QString sequenceExportContainer(const QString& profile)
{ return profile == QStringLiteral("mp4_h264") ? QStringLiteral("mp4") : QStringLiteral("mov"); }
QString sequenceExportVideoCodec(const QString& profile)
{ return profile == QStringLiteral("prores_422_hq") ? QStringLiteral("prores")
    : profile == QStringLiteral("dnxhr_hqx") ? QStringLiteral("dnxhd") : QStringLiteral("h264"); }
QString sequenceExportAudioCodec(const QString& profile)
{ return profile == QStringLiteral("mp4_h264") ? QStringLiteral("aac") : QStringLiteral("pcm_s24le"); }

} // namespace sceneforge::media
