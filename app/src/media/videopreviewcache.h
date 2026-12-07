#pragma once
#include "../platform/nativevideoframes.h"
#include "../platform/mediatemporarydirectory.h"
#include <QFile>

namespace sceneforge::media {
// 缓存仅用于当前试听，逐帧有损缩略预览不作为成片或调色输出。
class VideoPreviewCache final {
public:
    VideoPreviewCache();
    bool prepare(const QString& path, qint64 firstTicks, qint64 endTicks, const std::atomic_bool& cancelled,
                 QString* error, const std::function<void()>& progress = {});
    QImage frameAt(qint64 ticks, bool* gap, QString* error);
    platform::NativeVideoTiming timing() const { return m_timing; }
    int frameCount() const { return int(m_frames.size()); }
private:
    struct Frame { qint64 start = 0, end = 0, offset = 0, bytes = 0; };
    platform::MediaTemporaryDirectory m_directory;
    QFile m_file;
    QList<Frame> m_frames;
    platform::NativeVideoTiming m_timing;
    int m_previous = -1;
    QImage m_image;
};
}
