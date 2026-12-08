#pragma once
#include "../project/editsequence.h"
#include <QSize>
#include <QVariantMap>

namespace sceneforge::media {
struct SequencePreviewPlan {
    qint64 firstFrame = 0, endFrame = 0, firstSample = 0, endSample = 0;
    QSize displaySize;
    int maximumDimension = 640;
    qint64 pictureBytes = 0;
    QString multicamGroupId{};
    bool operator==(const SequencePreviewPlan&) const = default;
};
constexpr qint64 maximumSequencePreviewBytes = 2LL * 1024 * 1024 * 1024;
// 预览规格独立于作品画幅；只缩小、不裁剪、不改变保存的剪辑版本。
bool makeSequencePreviewPlan(const project::EditSequenceDraft& sequence, qint64 firstFrame, qint64 endFrame,
    int maximumDimension, SequencePreviewPlan* output, QString* error, const QString& multicamGroupId = {});
QVariantMap sequencePreviewPlanView(const SequencePreviewPlan& plan, FrameRate rate);
} // 命名空间 sceneforge::media
