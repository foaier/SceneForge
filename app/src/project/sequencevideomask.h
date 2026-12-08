#pragma once
#include <QPolygonF>
#include <QString>

namespace sceneforge::project {
struct SequenceMaskContour {
    QString id;
    QPolygonF points;
    bool operator==(const SequenceMaskContour&) const = default;
};
struct SequenceMaskKey {
    qint64 frame = 0;
    QString interpolation = "linear";
    QList<SequenceMaskContour> contours;
    bool operator==(const SequenceMaskKey&) const = default;
};
struct SequenceVideoMask {
    QList<SequenceMaskContour> contours;
    QList<SequenceMaskKey> keys;
    bool inverted = false;
    bool operator==(const SequenceVideoMask&) const = default;
};
// 轮廓身份用于匹配关键帧，点顺序表示对应顶点；改变拓扑时只允许保持插值。
bool validateSequenceVideoMask(const SequenceVideoMask& mask, qint64 firstFrame, qint64 endFrame, QString* error);
// 对已校验的数据求值。无关键帧使用常量轮廓，区间外使用最近关键帧。
QList<QPolygonF> sequenceVideoMaskContours(const SequenceVideoMask& mask, qint64 sourceFrame);
}
