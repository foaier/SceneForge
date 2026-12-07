#pragma once
#include "decodedmediaprobe.h"

namespace sceneforge::media {
QString defaultMediaProbeWorker();
// 同步后台任务接口：通过独立进程执行解码；取消/期限到达会结束子进程并丢弃其结果。
// 调用方保持原件快照存活；本函数不接受外部服务或回执缓存作为可信解码结果。
bool probeMediaInWorker(const QString& workerPath, const DecodedProbeRequest& request,
    const std::atomic_bool& cancelled, DecodedStreamProbe* output, QString* error);
} // 命名空间 sceneforge::media
