#pragma once
#include "decodedmediaprobe.h"
#include <QList>

namespace sceneforge::media {
// 容器申报的流清单只用于选择；不能替代选定流的完整解码核验。
struct MediaStreamHeader {
    int index = -1;
    QString type, codec, language;
    bool decoderAvailable = false, attachedPicture = false;
    int width = 0, height = 0, sampleRate = 0, channels = 0;
    qint64 durationTicks = -1;
    int timeBaseNumerator = 0, timeBaseDenominator = 1;
    bool operator==(const MediaStreamHeader&) const = default;
};
struct MediaStreamInventory {
    QString sha256, revisionId, decoderId, container;
    qint64 fileSize = 0;
    QList<MediaStreamHeader> streams;
    bool operator==(const MediaStreamInventory&) const = default;
};
QJsonObject mediaStreamInventoryJson(const MediaStreamInventory& inventory);
QString mediaStreamInventoryRevision(const MediaStreamInventory& inventory);
bool readMediaStreamInventory(const QJsonObject& json, MediaStreamInventory* output, QString* error);
bool inspectMediaStreams(const DecodedProbeRequest& request, const std::atomic_bool& cancelled,
    MediaStreamInventory* output, QString* error);
bool inspectMediaStreamsInWorker(const QString& workerPath, const DecodedProbeRequest& request,
    const std::atomic_bool& cancelled, MediaStreamInventory* output, QString* error);
} // 命名空间 sceneforge::media
