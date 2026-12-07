#include "videopreviewcache.h"
#include <QBuffer>
#include <QDir>
#include <QImageWriter>
#include <algorithm>

namespace sceneforge::media {
VideoPreviewCache::VideoPreviewCache() : m_directory(QStringLiteral("video-preview")), m_file(m_directory.filePath("frames.cache")) {}
bool VideoPreviewCache::prepare(const QString& path, qint64 firstTicks, qint64 endTicks,
    const std::atomic_bool& cancelled, QString* error, const std::function<void()>& progress)
{
    m_frames.clear(); m_previous = -1; m_image = {};
    if (!m_directory.isValid() || !m_file.open(QIODevice::ReadWrite | QIODevice::NewOnly)) { *error = QStringLiteral("无法建立画面预览缓存。"); return false; }
    m_timing = platform::readNativeVideoFrames(path, firstTicks, endTicks, cancelled,
        [&](const QImage& frame, qint64 start, qint64 end) {
            if (cancelled.load()) return false;
            const auto image = frame.width() > 1280 || frame.height() > 720 ? frame.scaled(1280, 720, Qt::KeepAspectRatio, Qt::SmoothTransformation) : frame;
            QByteArray bytes; QBuffer memory(&bytes); memory.open(QIODevice::WriteOnly);
            QImageWriter writer(&memory, "jpeg"); writer.setQuality(88);
            if (!writer.write(image)) { *error = QStringLiteral("画面预览编码不可用：") + writer.errorString(); return false; }
            if (bytes.size() > 16LL * 1024 * 1024 || m_file.pos() > 2LL * 1024 * 1024 * 1024 - bytes.size()) {
                *error = QStringLiteral("本句画面预览缓存超过 2 GiB，请缩小录音片段后再试。"); return false;
            }
            const auto offset = m_file.pos();
            if (m_file.write(bytes) != bytes.size()) { *error = QStringLiteral("画面预览缓存写入失败。"); return false; }
            m_frames.append({start, end, offset, bytes.size()}); return true;
        }, progress);
    if (!m_timing.success) { if (error->isEmpty()) *error = m_timing.error; return false; }
    if (!m_file.flush()) { *error = QStringLiteral("无法完整保存画面预览缓存。"); return false; }
    return !cancelled.load();
}
QImage VideoPreviewCache::frameAt(qint64 ticks, bool* gap, QString* error)
{
    const auto next = std::upper_bound(m_frames.cbegin(), m_frames.cend(), ticks,
        [](qint64 value, const Frame& frame) { return value < frame.start; });
    if (next == m_frames.cbegin() || (next - 1)->end <= ticks) { *gap = true; return {}; }
    *gap = false;
    const auto index = int(next - m_frames.cbegin()) - 1;
    if (index == m_previous) return m_image;
    const auto& frame = m_frames[index];
    if (!m_file.seek(frame.offset)) { *error = QStringLiteral("无法定位预览画面。"); return {}; }
    const auto bytes = m_file.read(frame.bytes);
    QImage image;
    if (bytes.size() != frame.bytes || !image.loadFromData(bytes, "jpeg")) { *error = QStringLiteral("预览画面缓存读取不完整。"); return {}; }
    m_previous = index; m_image = image; return image;
}
}
