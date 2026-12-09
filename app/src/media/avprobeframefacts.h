#pragma once
#include "decodedmediaprobe.h"
extern "C" {
#include <libavformat/avformat.h>
}

namespace sceneforge::media {
// 只累计实际帧事实，不持有解码器或媒体路径，也不将未知时间补成推测时间。
class AvProbeFrameFacts final {
public:
    AvProbeFrameFacts(AVStream* stream, DecodedStreamProbe* result, bool trimAudioPadding = false);
    ~AvProbeFrameFacts();
    AvProbeFrameFacts(const AvProbeFrameFacts&) = delete;
    AvProbeFrameFacts& operator=(const AvProbeFrameFacts&) = delete;
    void append(const AVFrame* frame);
    void finish();
private:
    void appendVideo(const AVFrame* frame);
    void appendAudio(const AVFrame* frame);
    void appendTiming(const AVFrame* frame);
    AVStream* m_stream;
    DecodedStreamProbe* m_result;
    AVChannelLayout m_layout{};
    int m_format = -1;
    bool m_trimAudioPadding = false;
    qint64 m_previousTimestamp = AV_NOPTS_VALUE, m_previousDuration = 0;
    bool m_haveTimestamp = false;
};
} // 命名空间 sceneforge::media
