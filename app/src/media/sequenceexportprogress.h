#pragma once
#include <QString>
#include <atomic>

namespace sceneforge::media {
bool writeSequenceExportProgress(const QString& path, qint64 done, qint64 total,
    const std::atomic_bool& cancelled);
}
