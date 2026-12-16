#include "sequenceexportprogress.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>

namespace sceneforge::media {
bool writeSequenceExportProgress(const QString& path, qint64 done, qint64 total,
    const std::atomic_bool& cancelled)
{
    const auto bytes = QJsonDocument(QJsonObject{{"formatVersion", 1}, {"done", done}, {"total", total}})
        .toJson(QJsonDocument::Compact);
    // Windows readers can momentarily deny replacement of an existing file.
    // Keep atomic publication and retry a rename conflict for at most 310 ms;
    // persistent I/O errors still fail the export, and cancellation stays live.
    for (int attempt = 0; attempt < 32 && !cancelled.load(); ++attempt) {
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return false;
        if (file.commit()) return true;
        if (file.error() != QFileDevice::RenameError || attempt == 31) return false;
        QThread::msleep(10);
    }
    return false;
}
}
