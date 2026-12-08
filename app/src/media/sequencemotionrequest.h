#pragma once
#include "framemotion.h"
#include "sequencerendersnapshot.h"
#include <QJsonObject>
#include <QSize>

namespace sceneforge::media {
constexpr qint64 maximumMotionAnalysisFrames = 10000;
constexpr qsizetype maximumMotionResultBytes = 4 * 1024 * 1024;
struct SequenceMotionRequest {
    SequenceRenderSnapshot snapshot;
    QSize displaySize;
    FrameMotionSettings settings;
};
using SequenceMotionResult = FrameMotionResult;
bool validateSequenceMotionRequest(const SequenceMotionRequest& request, QString* error);
bool encodeSequenceMotionRequest(const SequenceMotionRequest& request, QByteArray* output, QString* error);
bool decodeSequenceMotionRequest(const QByteArray& bytes, SequenceMotionRequest* output, QString* error);
bool encodeSequenceMotionResult(const SequenceMotionResult& result, const SequenceMotionRequest& request,
    const QByteArray& requestSha256, QByteArray* output, QString* error);
bool decodeSequenceMotionResult(const QByteArray& bytes, const SequenceMotionRequest& request,
    const QByteArray& requestSha256, SequenceMotionResult* output, QString* error);
} // 命名空间 sceneforge::media
