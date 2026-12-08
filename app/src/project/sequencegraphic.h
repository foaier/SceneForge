#pragma once
#include "../media/frameboundary.h"
#include "graphicanimation.h"
#include <QList>
#include <QSet>
#include <QString>
#include <optional>

namespace sceneforge::project {
struct SequenceImageSource {
    QString referenceId, assetId, sha256;
    bool allowUntaggedSRgb = false;
    double opacity = 1;
    bool operator==(const SequenceImageSource&) const = default;
};
// 时间使用精确秒数，布局使用画幅比例；换帧率或画幅不会反写取整后的显示值。
struct SequenceGraphicClip {
    QString id, name, kind = "text";
    media::FrameBoundary start, end;
    double x = .1, y = .1, width = .8, height = .2;
    QString color = "#FFFFFFFF";
    QString text, fontFamily;
    double fontSize = .08; // 相对版本画面高度。
    bool bold = false;
    QString alignment = "center";
    std::optional<SequenceImageSource> image{};
    std::optional<GraphicAnimation> animation{};
    bool operator==(const SequenceGraphicClip&) const = default;
};
struct SequenceGraphicTrack {
    QString id, name;
    bool visible = true;
    QList<SequenceGraphicClip> clips;
    bool operator==(const SequenceGraphicTrack&) const = default;
};
bool validateSequenceGraphics(const QList<SequenceGraphicTrack>& tracks, media::FrameRate rate,
    QSet<QString>* identities, qsizetype* clipCount, QString* error);
bool sequenceGraphicsUseFonts(const QList<SequenceGraphicTrack>& tracks);
} // 命名空间 sceneforge::project
