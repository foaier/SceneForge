#pragma once
#include "../project/sequencevideoeffect.h"
#include <QImage>
#include <QRect>

namespace sceneforge::media {
struct SequenceEffectLayer {
    QImage image;
    QString blend = "normal";
};
// 所有效果在固定画布内生成新帧；QImage 独占写入，不修改输入或原媒体。
bool renderSequenceVideoEffects(const QImage& input, QSize canvas, QRect contentArea,
    qint64 sourceFrame, const QList<project::SequenceVideoEffect>& effects, SequenceEffectLayer* output, QString* error);
bool compositeSequenceEffectLayer(QImage* canvas, const SequenceEffectLayer& layer, QString* error);
} // 命名空间 sceneforge::media
