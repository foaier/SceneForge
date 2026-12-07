#include "exportaudio.h"

namespace sceneforge::probe {

ExportAudio::ExportAudio(Mlt::Profile &settings, Mlt::Tractor &graph, int repeats,
                         const QString &unavailablePath)
    : dialogue_(std::make_shared<RationalWaveSource>(QStringLiteral("fixtures/dialogue.wav"),
                                                    FrameSampleClock(25, 1, 48000), 0)),
      music_(std::make_shared<RationalWaveSource>(QStringLiteral("fixtures/music.wav"),
                                                 FrameSampleClock(25, 1, 48000), 3)),
      dialogueTrack_(settings), musicTrack_(settings)
{
    require(repeats >= 1 && repeats <= 100, "export audio cycle count invalid");
    require(media::probeWaveAudio(dialogue_->path, &dialogue_->format, &dialogue_->error)
                && media::probeWaveAudio(music_->path, &music_->format, &music_->error),
            "export PCM inputs invalid");
    if (!unavailablePath.isEmpty()) {
        dialogue_->unavailableFrame = 10;
        dialogue_->unavailablePath = unavailablePath;
    }
    auto first = rationalWaveProducer(settings, dialogue_);
    auto second = rationalWaveProducer(settings, music_);
    first->set("length", 25);
    second->set("length", 25);
    require(first->set_in_and_out(0, 24) == 0 && second->set_in_and_out(0, 24) == 0,
            "export PCM active ranges invalid");
    for (int cycle = 0; cycle < repeats; ++cycle)
        require(dialogueTrack_.append(*first, 0, 24) == 0 && dialogueTrack_.blank(14) == 0
                    && musicTrack_.blank(2) == 0 && musicTrack_.append(*second, 0, 24) == 0
                    && musicTrack_.blank(11) == 0, "export sound tracks failed");
    dialogueTrack_.set("hide", 1);
    musicTrack_.set("hide", 1);
    require(graph.set_track(dialogueTrack_, 2) == 0 && graph.set_track(musicTrack_, 3) == 0,
            "export audio attachment failed");
    for (int track : {2, 3}) {
        Mlt::Transition mix(settings, "mix");
        require(mix.is_valid(), "export audio mix service missing");
        mix.set("sum", 1);
        mix.set("start", 1.0);
        mix.set("always_active", 1);
        graph.plant_transition(mix, 0, track);
    }
}

void ExportAudio::verifySources() const
{
    // consumer 已停止后读取来源状态，避免跨线程访问 QString；错误不能被默认静音掩盖。
    require(dialogue_->error.isEmpty() && music_->error.isEmpty(),
            "export PCM source failed: " + (dialogue_->error + music_->error).toStdString());
}

bool ExportAudio::failed() const
{
    return dialogue_->failed.load() || music_->failed.load();
}

int ExportAudio::dialogueFramesRead() const
{
    return dialogue_->framesRead.load();
}

} // 命名空间 sceneforge::probe
