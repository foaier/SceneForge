#pragma once
#include "sequencevideomask.h"
#include "sequencemotiontrack.h"
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <optional>

namespace sceneforge::project {
// 关键帧使用原素材帧坐标；拆分、移动及序列换帧率不会改变动画与素材的对应关系。
struct SequenceEffectKey {
    qint64 frame = 0;
    double value = 0;
    QString interpolation = "linear";
    bool operator==(const SequenceEffectKey&) const = default;
};
struct SequenceEffectCurve {
    double value = 0;
    QList<SequenceEffectKey> keys;
    bool operator==(const SequenceEffectCurve&) const = default;
};
struct SequenceVideoEffect {
    QString id, name, kind;
    bool enabled = true;
    qint64 firstFrame = 0, endFrame = 0;
    // transform: contain/cover/stretch；composite: normal/multiply/screen；其他类型无模式。
    QString mode;
    QMap<QString, SequenceEffectCurve> parameters;
    std::optional<SequenceVideoMask> mask{};
    std::optional<SequenceMotionTrack> motion{};
    bool operator==(const SequenceVideoEffect&) const = default;
};
struct SequenceEffectParameterSpec {
    QString label;
    double initial = 0, minimum = 0, maximum = 1;
};
QMap<QString, SequenceEffectParameterSpec> sequenceEffectParameterSpecs(const QString& kind);
bool isSequenceImageFilter(const QString& kind);
SequenceVideoEffect defaultSequenceVideoEffect(const QString& kind, qint64 sourceFrames, const QString& id);
bool validateSequenceVideoEffects(const QList<SequenceVideoEffect>& effects, qint64 sourceFrames, QString* error);
// 使用左端关键帧指定插值；区间外钳制到最近关键帧，无关键帧时使用固定值。
double sequenceEffectValue(const SequenceEffectCurve& curve, qint64 sourceFrame);
} // 命名空间 sceneforge::project
