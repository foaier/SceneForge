#pragma once
#include "sequencerendersnapshot.h"
#include <QStringList>
#include <QSize>

namespace sceneforge::media {
// 任务只传有界连续帧；64 位 RGBA 小端、Rec.709 原色、sRGB 传递、全范围且不透明。
struct SequenceVideoFrame {
    qint64 position = 0;
    int width = 0, height = 0;
    QByteArray rgba64;
};
constexpr qint64 maximumSequencePictureBytes = 512LL * 1024 * 1024;
constexpr qint64 maximumSequencePictureFrames = 128;
struct SequencePictureRequest {
    SequenceRenderSnapshot snapshot;
    qint64 firstFrame = 0, endFrame = 0;
    qint64 maximumBytes = maximumSequencePictureBytes;
    QSize displaySize{};
    QString multicamGroupId{};
};
struct SequencePictureReceipt {
    qint64 firstFrame = 0, frameCount = 0, byteCount = 0;
    int width = 0, height = 0;
    QString sha256;
    QStringList frameSha256;
};
bool validSequencePictureRange(const SequencePictureRequest& request);
// 长边等比缩小、短边取最近整数像素（至少一像素）；不要求宽高有公约数。
QSize scaledSequenceDisplaySize(QSize original, int maximumDimension);
QSize sequencePictureSize(const SequencePictureRequest& request);
bool encodeSequencePictureRequest(const SequencePictureRequest& request, QByteArray* output, QString* error);
bool decodeSequencePictureRequest(const QByteArray& bytes, SequencePictureRequest* output, QString* error);
QJsonObject sequencePictureReceiptJson(const SequencePictureReceipt& receipt, const QByteArray& requestSha256);
bool readSequencePictureReceipt(const QJsonObject& object, const SequencePictureRequest& request,
    const QByteArray& requestSha256, SequencePictureReceipt* output, QString* error);
} // 命名空间 sceneforge::media
