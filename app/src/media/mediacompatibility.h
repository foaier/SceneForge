#pragma once
#include "decodedmediaprobe.h"
#include "mediastreaminventory.h"
#include "../project/editsequenceformat.h"
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>

namespace sceneforge::media {
enum class MediaSupportStatus { Supported, Limited, Pending, Unsupported };
struct MediaSupportAssessment {
    MediaSupportStatus status = MediaSupportStatus::Pending;
    QStringList reasons, adaptations;
    bool canProcess() const { return status == MediaSupportStatus::Supported || status == MediaSupportStatus::Limited; }
};
// 按实际解码事实评估当前剪辑及预览范围；不从文件后缀推断兼容性。
MediaSupportAssessment assessMediaCompatibility(const DecodedStreamProbe& probe, const project::SequenceFormat& target);
QString mediaSupportKey(MediaSupportStatus status);
QString mediaSupportLabel(MediaSupportStatus status);
QVariantMap describeMediaCompatibility(const DecodedStreamProbe& probe, const project::SequenceFormat& target);
QVariantList describeMediaStreams(const MediaStreamInventory& inventory);
QVariantList mediaSupportMatrix();
} // 命名空间 sceneforge::media
