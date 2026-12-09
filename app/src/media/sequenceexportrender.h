#pragma once

#include "sequenceexportrequest.h"
#include <QJsonObject>
#include <atomic>
#include <atomic>

namespace sceneforge::media {

bool renderSequenceExport(const SequenceExportRequest& request, const QByteArray& requestBytes,
    const QString& taskDirectory, std::atomic_bool& cancelled, QJsonObject* receipt, QString* error);

} // namespace sceneforge::media
