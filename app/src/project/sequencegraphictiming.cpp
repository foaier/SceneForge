#include "sequencegraphictiming.h"
#include <stdexcept>

namespace sceneforge::project {
void trimSequenceGraphic(SequenceGraphicClip* clip, media::FrameBoundary start, media::FrameBoundary end)
{
    if (!clip || !media::validFrameBoundary(start) || !media::validFrameBoundary(end)
        || start.numerator < 0 || media::subtractFrameBoundaries(end,start).numerator <= 0)
        throw std::invalid_argument("图形裁剪时间无效。");
    auto candidate = *clip;
    if (candidate.animation) {
        QString error; GraphicAnimation animation;
        if (!trimGraphicAnimation(*candidate.animation,media::subtractFrameBoundaries(start,clip->start),&animation,&error))
            throw std::invalid_argument(error.toStdString());
        candidate.animation = std::move(animation);
    }
    candidate.start = start; candidate.end = end; *clip = std::move(candidate);
}
}
