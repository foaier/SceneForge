#include "probechecks.h"
#include "framesampleclock.h"
#ifdef SCENEFORGE_PROBE_AVFORMAT
#include "rationalwaveproducer.h"
#include "deviceplaybackgraph.h"
#include "exportprobe.h"
#include "fractionalexport.h"
#include "colorexport.h"
#endif

#include <chrono>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string_view>

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 3)
        return 2;
    int result = 0;
    try {
        // 仓库目录由 CTest 指向独立构建，不从系统加载未知模块。
        std::unique_ptr<Mlt::Repository> repository(Mlt::Factory::init(std::getenv("MLT_REPOSITORY")));
        sceneforge::probe::require(repository != nullptr, "MLT factory initialization failed");
        const auto started = std::chrono::steady_clock::now();
        const std::string_view name(argv[1]);
        sceneforge::probe::require((argc == 3) == name.starts_with("export_"), "invalid probe arguments");
        if (name == "sequence")
            sceneforge::probe::checkSequence();
        else if (name == "composite")
            sceneforge::probe::checkComposite();
        else if (name == "keyframes")
            sceneforge::probe::checkKeyframes();
        else if (name == "audio")
            sceneforge::probe::checkAudio();
        else if (name == "clock")
            sceneforge::probe::checkClock();
        else if (name == "rational_clock")
            sceneforge::probe::checkRationalClock();
#ifdef SCENEFORGE_PROBE_AVFORMAT
        else if (name == "files")
            sceneforge::probe::checkFiles(false);
        else if (name == "file_composite")
            sceneforge::probe::checkFileComposite(false);
        else if (name == "h264")
            sceneforge::probe::checkFiles(true);
        else if (name == "h264_composite")
            sceneforge::probe::checkFileComposite(true);
        else if (name == "file_audio")
            sceneforge::probe::checkFileAudio();
        else if (name == "rational_wave")
            sceneforge::probe::checkRationalWaveGraph();
        else if (name == "affine")
            sceneforge::probe::checkFileComposite(false, true);
        else if (name == "h264_affine")
            sceneforge::probe::checkFileComposite(true, true);
        else if (name == "device_playback")
            sceneforge::probe::checkDevicePlayback();
        else if (name == "color_input")
            sceneforge::probe::checkColorInput();
        else if (name == "color_unknown_fidelity")
            sceneforge::probe::checkColorInput(true);
        else if (name == "color_override")
            sceneforge::probe::checkColorOverride();
        else if (name.starts_with("export_fractional_"))
            sceneforge::probe::runFractionalExport(std::string(name), argv[2]);
        else if (name.starts_with("export_color_"))
            sceneforge::probe::runColorExport(std::string(name), argv[2]);
        else if (name.starts_with("export_"))
            sceneforge::probe::runExportProbe(std::string(name), argv[2]);
#endif
        else
            throw std::runtime_error("unknown check");
        const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started);
        std::cout << "PASS " << name << " elapsed_seconds=" << elapsed.count() << '\n';
    } catch (const std::exception &error) {
        std::cerr << "FAIL " << argv[1] << ": " << error.what() << '\n';
        result = 1;
    }
    // 所有帧、服务和仓库包装析构后再关闭全局工厂。
    Mlt::Factory::close();
    return result;
}
