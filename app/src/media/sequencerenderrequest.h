#pragma once
#include "sequencemixrender.h"

namespace sceneforge::media {
constexpr qsizetype maximumSequenceRequestBytes = 21 * 1024 * 1024;
struct SequenceRenderRequest {
    SequenceRenderSnapshot snapshot;
    qint64 firstSample = 0, endSample = 0;
    qint64 maximumBytes = 2LL * 1024 * 1024 * 1024;
};
bool encodeSequenceRenderRequest(const SequenceRenderRequest& request, QByteArray* output, QString* error);
bool decodeSequenceRenderRequest(const QByteArray& bytes, SequenceRenderRequest* output, QString* error);
QJsonObject sequenceMixReceiptJson(const SequenceMixReceipt& receipt, const QByteArray& requestSha256);
bool readSequenceMixReceipt(const QJsonObject& object, const SequenceRenderRequest& request,
    const QByteArray& requestSha256, SequenceMixReceipt* output, QString* error);
} // 命名空间 sceneforge::media
