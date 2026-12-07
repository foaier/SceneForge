#include "framesampleclock.h"
#include "probechecks.h"

#include <array>
#include <iostream>
#include <limits>

namespace sceneforge::probe {

void checkRationalClock()
{
    // 这些整周期值来自 NTSC 有理数定义，与 MLT 浮点辅助函数无关。
    struct Case { int numerator; int frames; std::int64_t cycleSamples; std::int64_t hourSamples; };
    for (const auto test : {Case{24000, 86313, 10010, 172798626},
                            Case{30000, 107892, 8008, 172799827},
                            Case{60000, 215784, 4004, 172799827}}) {
        const FrameSampleClock clock(test.numerator, 1001, 48000);
        const FrameSampleClock equivalent(test.numerator * 2, 2002, 48000);
        require(clock.sampleBoundary(0) == 0 && clock.sampleBoundary(5) == test.cycleSamples,
                "exact five-frame cycle mismatch");
        std::int64_t total = 0;
        for (int frame = 0; frame < test.frames; ++frame) {
            const auto first = clock.sampleBoundary(frame);
            const auto last = clock.sampleBoundary(frame + 1);
            require(last > first && last == equivalent.sampleBoundary(frame + 1),
                    "rational normalization/nonempty interval failed");
            total += last - first;
            require(clock.frameContainingSample(first) == frame
                        && clock.frameContainingSample(last - 1) == frame,
                    "device sample inverse selected the wrong video frame");
            if (frame % 5 == 0)
                require(first == frame / 5 * test.cycleSamples, "five-frame cycle accumulated drift");
        }
        require(total == test.hourSamples, "one-hour cumulative sample count mismatch");
        std::cout << "rational rate=" << test.numerator << "/1001 samples=" << total << " drift=0\n";
    }
    const FrameSampleClock maximum(240, 1, 192000);
    require(maximum.sampleBoundary(maximum.maximumFrame()) == 16588800000LL,
            "24-hour high-rate boundary overflow");
    require(maximum.frameContainingSample(16588799999LL) == maximum.maximumFrame() - 1,
            "last representable device sample mapping failed");
    const FrameSampleClock lower(1, 1, 8000);
    require(lower.sampleBoundary(86400) == 691200000, "low-rate boundary mismatch");
    const FrameSampleClock fractionalAudio(24000, 1001, 44100);
    require(fractionalAudio.sampleBoundary(5) == 9197, "44100 Hz nearest-sample rounding mismatch");
    int rejected = 0;
    for (const auto invalid : {std::array{0, 1, 48000}, std::array{25, 0, 48000},
                              std::array{-1, 1, 48000}, std::array{241, 1, 48000},
                              std::array{25, 1, 0}}) {
        try {
            const FrameSampleClock clock(invalid[0], invalid[1], invalid[2]);
        } catch (const std::invalid_argument &) {
            ++rejected;
        }
    }
    for (const auto invalid : {std::int64_t{-1}, maximum.maximumFrame() + 1,
                               std::numeric_limits<std::int64_t>::max()}) {
        try {
            maximum.sampleBoundary(invalid);
        } catch (const std::out_of_range &) {
            ++rejected;
        }
    }
    for (const auto invalid : {std::int64_t{-1}, maximum.sampleBoundary(maximum.maximumFrame()),
                               std::numeric_limits<std::int64_t>::max()}) {
        try {
            maximum.frameContainingSample(invalid);
        } catch (const std::out_of_range &) {
            ++rejected;
        }
    }
    require(rejected == 11, "invalid or overflowing time input was accepted");
}

} // 命名空间 sceneforge::probe
