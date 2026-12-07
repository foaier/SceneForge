#pragma once
#include "decodedmediaprobe.h"
#include <QElapsedTimer>
#include <QFile>
#include <stdexcept>
extern "C" {
#include <libavformat/avformat.h>
}

namespace sceneforge::media {
void requireProbe(bool condition, const QString& message);
void checkProbeCode(int code, const QString& operation);
// 自定义只读 I/O：解复用器只能读这个已核验文件，不能跟随媒体中的外部地址。
class AvProbeInput final {
public:
    AvProbeInput(const DecodedProbeRequest& request, const std::atomic_bool& cancelled);
    ~AvProbeInput();
    AvProbeInput(const AvProbeInput&) = delete;
    AvProbeInput& operator=(const AvProbeInput&) = delete;
    void open();
    void checkStop() const;
    void verifyFile();
    AVFormatContext* context() const { return m_context; }
private:
    bool stopped() const;
    static int read(void* opaque, uint8_t* data, int bytes);
    static int64_t seek(void* opaque, int64_t offset, int origin);
    static int interrupt(void* opaque);
    DecodedProbeRequest m_request;
    const std::atomic_bool& m_cancelled;
    QElapsedTimer m_clock;
    QFile m_file;
    AVIOContext* m_io = nullptr;
    AVFormatContext* m_context = nullptr;
};
QString probeRuntimeIdentity();
} // 命名空间 sceneforge::media
