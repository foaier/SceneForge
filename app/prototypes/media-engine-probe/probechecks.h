#pragma once

#include <Mlt.h>
#include <memory>
#include <stdexcept>
#include <string>

namespace sceneforge::probe {

inline void require(bool condition, const std::string &message)
{
    if (!condition)
        throw std::runtime_error(message);
}

inline Mlt::Profile profile(int numerator = 25, int denominator = 1)
{
    Mlt::Profile result;
    result.set_width(640);
    result.set_height(360);
    result.set_frame_rate(numerator, denominator);
    result.set_sample_aspect(1, 1);
    result.set_display_aspect(16, 9);
    result.set_progressive(1);
    result.set_colorspace(709);
    result.set_explicit(1);
    return result;
}

inline std::unique_ptr<Mlt::Frame> frameAt(Mlt::Producer &producer, int position)
{
    require(producer.seek(position) == 0, "seek failed: " + std::to_string(position));
    std::unique_ptr<Mlt::Frame> frame(producer.get_frame());
    require(frame && frame->is_valid(), "no actual frame returned");
    return frame;
}

void checkSequence();
void checkComposite();
void checkKeyframes();
void checkAudio();
void checkClock();
void checkFiles(bool h264);
void checkFileComposite(bool h264, bool affine = false);
void checkFileAudio();
void checkColorInput(bool requireUnknownFidelity = false);
void checkColorOverride();

} // 命名空间 sceneforge::probe
