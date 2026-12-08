#pragma once
#include "../media/frameboundary.h"
#include <QList>
#include <QMap>
#include <QString>

namespace sceneforge::project {
struct GraphicAnimationKey {
    media::FrameBoundary time;
    double value = 0;
    QString interpolation = "linear";
    bool operator==(const GraphicAnimationKey&) const = default;
};
struct GraphicAnimationCurve {
    double value = 0;
    QList<GraphicAnimationKey> keys;
    bool operator==(const GraphicAnimationCurve&) const = default;
};
struct GraphicAnimationParameter { QString label; double initial, minimum, maximum; };
// 关键帧使用内容局部的精确秒数；offset 保存裁去的时间，移动片段不重启动画。
struct GraphicAnimation {
    bool enabled = true;
    media::FrameBoundary offset;
    QMap<QString,GraphicAnimationCurve> parameters;
    bool operator==(const GraphicAnimation&) const = default;
};
struct GraphicAnimationPose {
    double offsetX = 0, offsetY = 0, scaleX = 1, scaleY = 1, rotation = 0, opacity = 1;
    bool operator==(const GraphicAnimationPose&) const = default;
};
QMap<QString,GraphicAnimationParameter> graphicAnimationParameterSpecs();
// 两个已验证时间的精确比较，返回负数、零或正数。
int compareGraphicAnimationTimes(media::FrameBoundary a, media::FrameBoundary b);
GraphicAnimation defaultGraphicAnimation();
bool validateGraphicAnimation(const GraphicAnimation& animation, QString* error);
// localTime 为当前帧相对片段开始的精确时间；先核验全部曲线，失败不修改接收对象。
bool evaluateGraphicAnimation(const GraphicAnimation& animation, media::FrameBoundary localTime,
    GraphicAnimationPose* output, QString* error);
bool trimGraphicAnimation(const GraphicAnimation& animation, media::FrameBoundary removedTime,
    GraphicAnimation* output, QString* error);
}
