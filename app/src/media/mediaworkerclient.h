#pragma once
#include "decodedmediaprobe.h"
#include <QStringList>
#include <QProcessEnvironment>

namespace sceneforge::media {
QJsonObject mediaWorkerRequest(const DecodedProbeRequest& request);
bool writeMediaWorkerRequest(const QString& path, const QJsonObject& request, QString* error);
QProcessEnvironment isolatedMediaWorkerEnvironment(const QString& workerPath);
// 管理进程生命周期和有界信封；具体探测/缓存回执由调用方独立校验。
bool runMediaWorker(const QString& workerPath, const QString& requestPath, const QStringList& options,
    int timeoutMilliseconds, const std::atomic_bool& cancelled, QJsonObject* output, QString* error,
    const QProcessEnvironment* environment = nullptr);
} // 命名空间 sceneforge::media
