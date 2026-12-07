#include "audioclip.h"
#include "../media/pcmsample.h"
#include "projectdraft.h"
#include <QDateTime>
#include <QUuid>
#include <cmath>

namespace sceneforge::project {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
}
bool readAudioInteger(const QVariant& value, qint64* result)
{
    if (value.metaType().id() != QMetaType::Int && value.metaType().id() != QMetaType::LongLong
        && value.metaType().id() != QMetaType::Double) return false;
    const auto number = value.toDouble();
    if (!std::isfinite(number) || number < 0 || number > 9007199254740991.0 || std::floor(number) != number) return false;
    *result = static_cast<qint64>(number);
    return true;
}
QVariantMap audioClipMap(const AudioClipDraft& clip)
{
    const auto& f = clip.format;
    QVariantMap format{{"channels", f.channels}, {"sampleRate", f.sampleRate}, {"bitsPerSample", f.bitsPerSample}, {"frameBytes", f.frameBytes},
        {"frameCount", f.frameCount}, {"dataOffset", f.dataOffset}, {"dataBytes", f.dataBytes}};
    // 旧整数格式保持原序列化结构，避免已确认的媒体关联因新增默认字段而过期。
    if (f.floatingPoint) format.insert("encoding", QStringLiteral("float"));
    if (f.validBitsPerSample) format.insert("validBitsPerSample", f.validBitsPerSample);
    return {{"id", clip.id}, {"assetId", clip.assetId}, {"title", clip.title}, {"sourceDescription", clip.sourceDescription},
        {"rightsStatus", clip.rightsStatus}, {"rightsEvidence", clip.rightsEvidence}, {"createdAt", clip.createdAt}, {"status", clip.status},
        {"firstFrame", clip.firstFrame}, {"endFrame", clip.endFrame}, {"format", format}};
}
bool decodeAudioClip(const QVariantMap& value, AudioClipDraft* clip, QString* error)
{
    if (value.size() != 11 || value.value("format").metaType().id() != QMetaType::QVariantMap)
        return fail(error, QStringLiteral("音频候选结构无效。"));
    AudioClipDraft decoded;
    const QList<std::pair<QString, QString AudioClipDraft::*>> fields{
        {"id", &AudioClipDraft::id}, {"assetId", &AudioClipDraft::assetId}, {"title", &AudioClipDraft::title},
        {"sourceDescription", &AudioClipDraft::sourceDescription}, {"rightsStatus", &AudioClipDraft::rightsStatus},
        {"rightsEvidence", &AudioClipDraft::rightsEvidence}, {"createdAt", &AudioClipDraft::createdAt}, {"status", &AudioClipDraft::status}};
    for (const auto& [key, field] : fields) {
        if (value.value(key).metaType().id() != QMetaType::QString) return fail(error, QStringLiteral("音频候选包含非文本字段。"));
        decoded.*field = value.value(key).toString();
    }
    const auto format = value.value("format").toMap();
    qint64 channels, rate, bits, frameBytes;
    int optionalFields = 0;
    if (format.contains("encoding")) {
        if (format.value("encoding").metaType().id() != QMetaType::QString || format.value("encoding").toString() != "float")
            return fail(error, QStringLiteral("音频采样编码无效。"));
        decoded.format.floatingPoint = true; ++optionalFields;
    }
    if (format.contains("validBitsPerSample")) {
        qint64 validBits = 0;
        if (!readAudioInteger(format.value("validBitsPerSample"), &validBits) || validBits <= 0 || validBits > 31)
            return fail(error, QStringLiteral("音频有效位深无效。"));
        decoded.format.validBitsPerSample = int(validBits); ++optionalFields;
    }
    if (format.size() != 7 + optionalFields || !readAudioInteger(format.value("channels"), &channels) || !readAudioInteger(format.value("sampleRate"), &rate)
        || !readAudioInteger(format.value("bitsPerSample"), &bits) || !readAudioInteger(format.value("frameBytes"), &frameBytes)
        || !readAudioInteger(format.value("frameCount"), &decoded.format.frameCount) || !readAudioInteger(format.value("dataOffset"), &decoded.format.dataOffset)
        || !readAudioInteger(format.value("dataBytes"), &decoded.format.dataBytes) || !readAudioInteger(value.value("firstFrame"), &decoded.firstFrame)
        || !readAudioInteger(value.value("endFrame"), &decoded.endFrame) || channels > 2 || rate > 96000 || bits > 32 || frameBytes > 8)
        return fail(error, QStringLiteral("音频采样或片段范围无效。"));
    decoded.format.channels = int(channels); decoded.format.sampleRate = int(rate);
    decoded.format.bitsPerSample = int(bits); decoded.format.frameBytes = int(frameBytes);
    if (!media::supportedPcmFormat(decoded.format)) return fail(error, QStringLiteral("音频采样布局不受支持。"));
    *clip = std::move(decoded);
    return true;
}
bool validateAudioClip(const AudioClipDraft& clip, const MediaAssetDraft& asset, QString* error)
{
    const auto& f = clip.format;
    const bool compressed = QStringList{"mp3", "m4a", "aac"}.contains(asset.format);
    if (QUuid::fromString(clip.id).isNull() || asset.id != clip.assetId || asset.mediaType != "audio" || (asset.format != "wav" && !compressed)
        || clip.title.trimmed().isEmpty() || clip.title.size() > 200 || clip.sourceDescription.trimmed().isEmpty()
        || clip.sourceDescription.size() > 4000 || clip.rightsEvidence.size() > 4000
        || !QDateTime::fromString(clip.createdAt, Qt::ISODateWithMs).isValid()
        || !QStringList{"candidate", "accepted", "rejected"}.contains(clip.status)
        || !QStringList{"unknown", "pending", "authorized", "restricted", "unusable"}.contains(clip.rightsStatus)
        || (clip.rightsStatus == "authorized" && clip.rightsEvidence.trimmed().isEmpty()) || (clip.status == "accepted" && clip.rightsStatus == "unusable")
        || !media::supportedPcmFormat(f)
        || f.dataBytes <= 0 || f.dataBytes > 512LL * 1024 * 1024 || f.dataOffset < 12
        || (!compressed && (f.dataOffset > asset.fileSize || f.dataBytes > asset.fileSize - f.dataOffset))
        || (compressed && (asset.fileSize > 512LL * 1024 * 1024 || f.dataOffset != 44 || f.bitsPerSample != 16 || f.floatingPoint || f.validBitsPerSample != 0 || f.dataBytes > 512LL * 1024 * 1024 - 44))
        || f.frameCount != f.dataBytes / f.frameBytes || f.dataBytes % f.frameBytes
        || clip.firstFrame < 0 || clip.endFrame <= clip.firstFrame || clip.endFrame > f.frameCount)
        return fail(error, QStringLiteral("音频候选的身份、素材、来源、授权、格式或片段范围无效。"));
    return true;
}
} // 命名空间 sceneforge::project
