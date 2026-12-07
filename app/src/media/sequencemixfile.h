#pragma once
#include "sequencemltaudiograph.h"
#include "pcmsample.h"
#include "../platform/mediatemporarydirectory.h"

namespace sceneforge::media {
// 在媒体工作线程内生成指定采样区间的设备试听副本；不修改原音轨或剪辑范围。
// 所属进程须先完成受控 MLT 初始化，不能在主界面线程使用。
class SequenceMixFile final {
public:
    bool prepare(std::shared_ptr<const SequenceMediaSession> session, qint64 firstSample, qint64 endSample,
        std::shared_ptr<std::atomic_bool> cancelled, QString* error, qint64 maximumBytes = 2LL * 1024 * 1024 * 1024,
        const std::function<void(qint64, qint64)>& progress = {});
    QString path() const;
    WaveAudioInfo format() const { return m_format; }
    qint64 firstSample() const { return m_firstSample; }
    PcmConversionStats conversion() const { return m_conversion; }
    double peak() const { return m_peak; }
    bool verifySources(const std::atomic_bool& cancelled, QString* error) const;
private:
    std::unique_ptr<platform::MediaTemporaryDirectory> m_directory;
    std::shared_ptr<const SequenceMediaSession> m_session;
    WaveAudioInfo m_format;
    qint64 m_firstSample = 0;
    PcmConversionStats m_conversion;
    double m_peak = 0;
};
} // 命名空间 sceneforge::media
