#pragma once
#include "videoproxyplan.h"

namespace sceneforge::media {
// 可重建的代理登记不替代作品原件；原件身份、解码修订、生成组件和代理字节均独立绑定。
struct VideoProxyRecord {
    QString id, assetId, createdAt, generatorDigest;
    DecodedStreamProbe source, proxy;
    VideoProxyPlan plan;
};
QJsonObject videoProxyRecordJson(const VideoProxyRecord& record);
bool readVideoProxyRecord(const QJsonObject& json, VideoProxyRecord* output, QString* error);
} // 命名空间 sceneforge::media
