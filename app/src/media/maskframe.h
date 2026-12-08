#pragma once
#include <QImage>
#include <QPolygonF>
#include <QString>
#include <atomic>

namespace sceneforge::media {
struct FrameMaskSettings {
    // 各轮廓按画面比例记录；奇偶填充允许凹多边形、多区域及孔洞。
    QList<QPolygonF> contours;
    int featherRadius = 0;
    bool inverted = false;
    double opacity = 1, strength = 1;
};
// 仅修改透明度，保留原件／RGB。羽化采用有界的可分离均值滤波，边缘延拓。
bool applyFrameMask(const QImage& input, const FrameMaskSettings& settings,
    QImage* output, QString* error, const std::atomic_bool* cancelled = nullptr);
}
