#pragma once
#include "decodedmediaprobeclient.h"
#include "sequenceassetsnapshot.h"

namespace sceneforge::media {
struct SequenceDecodedSource {
    QString assetId;
    DecodedStreamProbe probe;
};
struct SequenceDecodedMedia {
    QByteArray contextDigest;
    QList<SequenceDecodedSource> sources;
};
// 对快照中的所有选定流实际解码，严格对照保存的探测修订与源范围，不重绑旧剪辑。
// 可在无界面的后台任务中调用；结果不是渲染图或播放能力证明。
bool probeSequenceMedia(const SequenceAssetSnapshot& snapshot, const QString& workerPath,
    const std::atomic_bool& cancelled, SequenceDecodedMedia* output, QString* error,
    int timeoutMilliseconds = 180000, const std::function<void(int, int)>& progress = {});
} // 命名空间 sceneforge::media
