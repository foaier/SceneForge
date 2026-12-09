#pragma once

#include "sequenceexportplan.h"
#include "sequencerendersnapshot.h"

namespace sceneforge::media {

constexpr qsizetype maximumSequenceExportRequestBytes = 21 * 1024 * 1024;

struct SequenceExportRequest {
    SequenceRenderSnapshot snapshot;
    SequenceExportOptions options;
};

bool encodeSequenceExportRequest(const SequenceExportRequest& request, QByteArray* output, QString* error);
bool decodeSequenceExportRequest(const QByteArray& bytes, SequenceExportRequest* output, QString* error);

} // namespace sceneforge::media
