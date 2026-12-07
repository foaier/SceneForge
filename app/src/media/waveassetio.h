#pragma once
#include <QString>
#include <atomic>

namespace sceneforge::media {
QString safeWaveAssetFile(const QString& root, const QString& relative);
bool verifyWaveAssetDigest(const QString& path, const QString& expected, qint64 size, const std::atomic_bool& cancelled, QString* error);
}
