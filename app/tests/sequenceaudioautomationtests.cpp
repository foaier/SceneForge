#include "../src/project/sequenceaudioautomation.h"
#include "../src/project/editsequence.h"

#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;

namespace {

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

void retainedSourcePosition()
{
    SequenceAudioClip clip;
    clip.sourceSampleRate = 44100;
    clip.sourceSampleCount = 88200;
    clip.sourceIn = 441;
    clip.sourceOut = clip.sourceSampleCount;

    SequenceAudioAutomation automation;
    automation.sourceAnchor = {0, 1};
    automation.envelope.gainDb.keys = {{0, 0}, {48000, -12}};
    clip.automation = automation;

    std::atomic_bool cancelled{false};
    QString error;
    std::vector<std::array<double, 2>> output;
    require(renderSequenceAudioAutomation(clip, 0, 2, cancelled, &output, &error), "initial render failed");
    const double atTenMilliseconds = std::pow(10.0, -0.12 / 20.0);
    require(output.size() == 2 && std::abs(output[0][0] - atTenMilliseconds) < 1e-12,
        "automation did not use the source-time anchor");

    // Advancing the native source by 10 ms and removing the same output range
    // leaves the visible source time unchanged, so automation keeps its value.
    clip.sourceIn = 882;
    clip.window = SequenceAudioWindow{-480, 48000, true};
    require(renderSequenceAudioAutomation(clip, 0, 2, cancelled, &output, &error), "trimmed render failed");
    require(output.size() == 2 && std::abs(output[0][0] - atTenMilliseconds) < 1e-12,
        "trimming reset automation at the visible clip edge");
}

void fractionalNativeTrim()
{
    SequenceAudioClip clip;
    clip.sourceSampleRate = 44100; clip.sourceSampleCount = 88200;
    clip.sourceIn = 442; clip.sourceOut = 44100;
    SequenceAudioAutomation automation;
    automation.sourceAnchor = {0, 1}; automation.envelope.gainDb.keys = {{0, 0}, {48000, -12}};
    clip.automation = automation;
    std::atomic_bool cancelled{false}; QString error;
    std::vector<std::array<double, 2>> output;
    require(renderSequenceAudioAutomation(clip, 0, 2, cancelled, &output, &error), "fractional native trim failed");
    // 原生采样移动一个点，在 48 kHz 曲线上产生 160/147 个采样，不能取整。
    for (int i = 0; i < 2; ++i) {
        const double seconds = 442.0 / 44100 + double(i) / 48000;
        require(std::abs(output[i][0] - std::pow(10.0, -12 * seconds / 20)) < 1e-12,
            "native trim rounded fractional envelope phase");
    }
    clip.sourceIn = 440; clip.automation->sourceAnchor = {1, 100};
    require(renderSequenceAudioAutomation(clip, 2, 2, cancelled, &output, &error), "negative fractional origin failed");
    // 起点在锚点之前时，负数商与正数余数也须保持同一个精确时间。
    const double seconds = 2.0 / 48000 - 1.0 / 44100;
    require(std::abs(output[0][0] - std::pow(10.0, -12 * seconds / 20)) < 1e-12,
        "negative fractional envelope phase was rounded toward zero");
}

void rejectedAutomationPreservesOutput()
{
    SequenceAudioClip clip;
    clip.sourceSampleRate = 44100;
    clip.sourceSampleCount = 44100;
    SequenceAudioAutomation automation;
    automation.sourceAnchor = {2, 1};
    clip.automation = automation;

    std::atomic_bool cancelled{false};
    QString error;
    std::vector<std::array<double, 2>> output{{0.25, -0.5}};
    require(!renderSequenceAudioAutomation(clip, 0, 1, cancelled, &output, &error),
        "out-of-range source anchor was accepted");
    require(output == std::vector<std::array<double, 2>>{{0.25, -0.5}},
        "rejected automation changed the previous output");
}

} // namespace

int main()
{
    try {
        retainedSourcePosition();
        fractionalNativeTrim();
        rejectedAutomationPreservesOutput();
        std::cout << "PASS source-time automation survives trimming and positive/negative fractional phase; invalid mapping preserves output\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "FAIL " << exception.what() << '\n';
        return 1;
    }
}
