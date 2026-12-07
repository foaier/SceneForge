#include "deviceplaybackgraph.h"

#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace sceneforge::probe {

DeviceProbeAudio::DeviceProbeAudio(const PlaybackLayout &layout, int startFrame)
    : settings_(profile(layout.rate, 1001)), clock_(layout.rate, 1001, 48000),
      dialogue_(std::make_shared<RationalWaveSource>(QStringLiteral("fixtures/dialogue-460s.wav"), clock_, 0)),
      music_(std::make_shared<RationalWaveSource>(QStringLiteral("fixtures/music-460s.wav"), clock_, 3)),
      dialogueTrack_(settings_), musicTrack_(settings_), graph_(settings_),
      nextFrame_(startFrame), endFrame_(layout.end)
{
    require(startFrame >= 0 && startFrame < layout.end, "device audio start out of range");
    require(media::probeWaveAudio(dialogue_->path, &dialogue_->format, &dialogue_->error)
                && media::probeWaveAudio(music_->path, &music_->format, &music_->error), "device PCM inputs invalid");
    auto first = rationalWaveProducer(settings_, dialogue_);
    auto second = rationalWaveProducer(settings_, music_);
    first->set("length", layout.end);
    second->set("length", layout.end - 3);
    require(first->set_in_and_out(0, layout.end - 1) == 0
                && second->set_in_and_out(0, layout.end - 4) == 0, "device audio ranges invalid");
    require(dialogueTrack_.append(*first, 0, layout.end - 1) == 0 && musicTrack_.blank(2) == 0
                && musicTrack_.append(*second, 0, layout.end - 4) == 0, "device audio tracks failed");
    require(graph_.set_track(dialogueTrack_, 0) == 0 && graph_.set_track(musicTrack_, 1) == 0,
            "device audio graph failed");
    Mlt::Transition mix(settings_, "mix");
    require(mix.is_valid(), "device audio mix unavailable");
    mix.set("sum", 1);
    mix.set("start", 1.0);
    mix.set("always_active", 1);
    graph_.plant_transition(mix, 0, 1);
}

qint64 DeviceProbeAudio::read(char *destination, qint64 bytes)
{
    require(destination && bytes > 0 && bytes % 8 == 0, "unaligned device PCM read");
    qint64 copied = 0;
    while (copied < bytes) {
        if (pendingOffset_ == pending_.size()) {
            if (nextFrame_ >= endFrame_) {
                error_ = QStringLiteral("原型声音读取超出序列范围");
                return -1;
            }
            if (nextFrame_ == failureFrame_) dialogue_->path = QStringLiteral("fixtures/absent-device-input.wav");
            auto frame = frameAt(graph_, nextFrame_);
            // MLT 会以静音代替部分音频回调错误，独立来源错误必须先于音频缓冲检查。
            if (!dialogue_->error.isEmpty() || !music_->error.isEmpty()) {
                error_ = dialogue_->error + music_->error;
                return -1;
            }
            auto format = mlt_audio_f32le;
            int frequency = 48000;
            int channels = 2;
            const auto expected = clock_.sampleBoundary(nextFrame_ + 1) - clock_.sampleBoundary(nextFrame_);
            int count = static_cast<int>(expected);
            const auto *pcm = static_cast<const float *>(frame->get_audio(format, frequency, channels, count));
            if (!dialogue_->error.isEmpty() || !music_->error.isEmpty()) {
                error_ = dialogue_->error + music_->error;
                return -1;
            }
            require(pcm && format == mlt_audio_f32le && frequency == 48000 && channels == 2 && count == expected,
                    "device graph returned a wrong PCM frame");
            pending_.resize(count * 8);
            for (int sample = 0; sample < count * 2; ++sample) {
                require(std::isfinite(pcm[sample]), "device graph returned non-finite PCM");
                qToLittleEndian(std::bit_cast<quint32>(pcm[sample]), pending_.data() + sample * 4);
            }
            pendingOffset_ = 0;
            maximumPending_ = std::max(maximumPending_, qint64(pending_.size()));
            ++nextFrame_;
        }
        const auto count = std::min(bytes - copied, pending_.size() - pendingOffset_);
        std::memcpy(destination + copied, pending_.constData() + pendingOffset_, static_cast<std::size_t>(count));
        copied += count;
        pendingOffset_ += count;
    }
    return copied;
}

DeviceProbeVideo::DeviceProbeVideo(const PlaybackLayout &layout)
    : layout_(layout), settings_(profile(layout.rate, 1001)), sequence_(settings_), graph_(settings_)
{
    const auto prefix = "fixtures/clock-markers-" + std::to_string(layout.rate);
    Mlt::Producer first(settings_, "loader", (prefix + "-0.mkv").c_str());
    Mlt::Producer second(settings_, "loader", (prefix + "-1.mkv").c_str());
    require(first.is_valid() && second.is_valid() && first.get_length() == 90 && second.get_length() == 90,
            "fractional-rate video input missing or wrong duration");
    first.set("audio_index", -1);
    second.set("audio_index", -1);
    for (int cycle = 0; cycle < layout.repeats; ++cycle)
        require(sequence_.append(first, 5, 5 + layout.firstEnd - 1) == 0 && sequence_.blank(2) == 0
                    && sequence_.append(second, 9, 9 + layout.cycleEnd - layout.secondStart - 1) == 0,
                "device video sequence failed");
    Mlt::Producer background(settings_, "colour", "#000000");
    background.set_in_and_out(0, layout.end - 1);
    require(graph_.set_track(background, 0) == 0 && graph_.set_track(sequence_, 1) == 0,
            "device video graph failed");
}

void DeviceProbeVideo::verifyFrame(int position)
{
    require(position >= 0 && position < layout_.end, "device requested a frame beyond the sequence");
    auto frame = frameAt(graph_, position);
    auto format = mlt_image_yuv422;
    int width = 640;
    int height = 360;
    const auto *image = frame->get_image(format, width, height);
    require(image && format == mlt_image_yuv422 && width == 640 && height == 360,
            "device video decode failed");
    const int cyclePosition = position % layout_.cycleEnd;
    const bool gap = cyclePosition >= layout_.firstEnd && cyclePosition < layout_.secondStart;
    const int marker = cyclePosition < layout_.firstEnd ? 5 + cyclePosition
        : 128 + 9 + cyclePosition - layout_.secondStart;
    for (int bit = 0; bit < 8; ++bit) {
        const int expected = gap ? 16 : 32 + 160 * ((marker >> bit) & 1);
        const auto *pixel = image + (180 * width + bit * 80 + 40) * 2;
        require(std::abs(pixel[0] - expected) <= 1 && std::abs(pixel[1] - 128) <= 1
                    && std::abs(pixel[3] - 128) <= 1,
                "device selected the wrong source frame at=" + std::to_string(position)
                    + " bit=" + std::to_string(bit) + " expected=" + std::to_string(expected)
                    + " actual=" + std::to_string(pixel[0]) + " u=" + std::to_string(pixel[1])
                    + " v=" + std::to_string(pixel[3]));
    }
}

QByteArray DeviceProbeVideo::rgbaFrame(int position)
{
    require(position >= 0 && position < layout_.end, "screen requested a frame beyond the sequence");
    auto frame = frameAt(graph_, position);
    auto format = mlt_image_rgba;
    int width = 640;
    int height = 360;
    const auto *image = frame->get_image(format, width, height);
    require(image && format == mlt_image_rgba && width == 640 && height == 360,
            "screen RGBA decode failed");
    // MLT 帧会在返回时释放；GUI 必须持有独立像素，不能跨线程保存裸解码地址。
    return QByteArray(reinterpret_cast<const char *>(image), width * height * 4);
}

} // 命名空间 sceneforge::probe
