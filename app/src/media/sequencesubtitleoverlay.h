#pragma once
#include "../project/sequencesubtitlestyle.h"

namespace sceneforge::media {
// 封存后的纯文本与实际采样范围；contentOffsetSamples 保留源字幕被裁去的时间。
struct SequenceSubtitleCue {
    QString segmentId, text;
    qint64 firstSample = 0, endSample = 0, contentOffsetSamples = 0;
    bool operator==(const SequenceSubtitleCue&) const = default;
};
struct SequenceSubtitleOverlay {
    QString bindingId;
    project::SequenceSubtitleStyle style;
    QList<SequenceSubtitleCue> cues;
    bool operator==(const SequenceSubtitleOverlay&) const = default;
};
bool validateSequenceSubtitleOverlays(const QList<SequenceSubtitleOverlay>& overlays, QString* error);
}
