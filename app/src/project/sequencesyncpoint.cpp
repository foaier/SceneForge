#include "sequencesyncpoint.h"
#include "sequencevideoretimecodec.h"
#include "sequencesynctime.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

namespace sceneforge::project {
namespace {
QString key(const QJsonObject& source)
{ return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(source).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex()); }
QJsonObject identity(const SequenceSource& source, const QString& kind)
{ return {{"kind", kind}, {"asset", source.assetId}, {"digest", source.sha256}, {"probe", source.probeRevisionId}, {"stream", source.streamIndex}}; }
}
std::optional<SequenceSyncMember> captureSequenceSyncPoint(const EditSequenceDraft& sequence, const QString& contentId)
{
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) if (clip.id == contentId) {
        const auto timeline = clip.window ? clip.window->origin.start : clip.timing ? clip.timing->start : media::frameBoundary(clip.startFrame, sequence.frameRate);
        auto source = identity(clip.source, "video");
        if (clip.retime) source.insert("retime", sequenceVideoRetimeJson(clip.retime));
        return SequenceSyncMember{clip.id, key(source), {timeline, media::frameBoundary(clip.sourceIn, clip.sourceRate)}};
    }
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) if (clip.id == contentId)
        return SequenceSyncMember{clip.id, key(identity(clip.source, "audio")), {sequenceSyncBoundary(clip.startSample, 48000),
            sequenceSyncSourceTime(clip.sourceIn, clip.sourceSampleRate, clip.window ? clip.window->first : 0)}};
    for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips) if (clip.id == contentId) {
        QJsonObject source{{"kind", clip.kind}};
        if (clip.image) { source["asset"] = clip.image->assetId; source["digest"] = clip.image->sha256; }
        return SequenceSyncMember{clip.id, key(source), {clip.start, {0, 1}}};
    }
    for (const auto& clip : sequence.subtitleBindings) if (clip.id == contentId)
        return SequenceSyncMember{clip.id, key({{"kind", "subtitle"}, {"track", clip.trackId}, {"revision", clip.trackRevisionId}}),
            {sequenceSyncBoundary(clip.startSample, 48000), sequenceSyncBoundary(clip.sourceInMilliseconds, 1000)}};
    return std::nullopt;
}
bool sequenceSyncTimeRemapped(const EditSequenceDraft& sequence, const QString& contentId)
{
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips)
        if (clip.id == contentId) return clip.retime.has_value();
    return false;
}
}
