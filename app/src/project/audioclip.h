#pragma once
#include "../media/waveaudio.h"
#include <QVariantMap>

namespace sceneforge::project {
struct MediaAssetDraft;
// 对白和场景声音共用的原件候选与片段，不包含具体剧情或时间线位置。
struct AudioClipDraft {
    QString id;
    QString assetId;
    QString title;
    QString sourceDescription;
    QString rightsStatus = QStringLiteral("unknown");
    QString rightsEvidence;
    QString createdAt;
    QString status = QStringLiteral("candidate");
    media::WaveAudioInfo format;
    qint64 firstFrame = 0;
    qint64 endFrame = 0;
    bool operator==(const AudioClipDraft&) const = default;
};
bool readAudioInteger(const QVariant& value, qint64* result);
QVariantMap audioClipMap(const AudioClipDraft& clip);
bool decodeAudioClip(const QVariantMap& value, AudioClipDraft* clip, QString* error);
bool validateAudioClip(const AudioClipDraft& clip, const MediaAssetDraft& asset, QString* error);
}
