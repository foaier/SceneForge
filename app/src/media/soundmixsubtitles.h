#pragma once
#include <QVariantMap>

namespace sceneforge::media {
// 只投影已保存的单镜头字幕和混音范围，不修改字幕或推断实际口型。
QVariantMap soundMixSubtitleSelection(const QVariantMap& baseline, const QString& trackId,
                                     qint64 firstFrame, qint64 endFrame);
QVariantList activeSoundMixSubtitles(const QVariantMap& selection, qint64 positionTicks);
}
