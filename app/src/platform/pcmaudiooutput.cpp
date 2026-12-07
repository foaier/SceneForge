#include "pcmaudiooutput.h"
#include "pcmaudiodeviceguard.h"
#include "../media/pcmsample.h"
#include <QTimer>
#include <QDebug>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace sceneforge::platform {
struct PcmAudioOutput::State {
    QTimer timer;
    QByteArray pcm;
    int frameBytes = 0;
    QString warning;
#ifdef Q_OS_WIN
    HWAVEOUT device = nullptr;
    WAVEHDR header{};
    bool prepared = false;
#endif
};

PcmAudioOutput::PcmAudioOutput(QObject* parent) : QObject(parent), m_state(std::make_unique<State>())
{
    m_state->timer.setInterval(15);
    connect(&m_state->timer, &QTimer::timeout, this, [this] {
#ifdef Q_OS_WIN
        if (m_state->device && (m_state->header.dwFlags & WHDR_DONE)) {
            QString error;
            if (stop(&error)) emit finished();
            else emit failed(error);
        }
#endif
    });
}
PcmAudioOutput::~PcmAudioOutput()
{
    QString error;
    if (!stop(&error)) {
        // 异常驱动拒绝归还缓冲区时宁可留到进程结束，不能释放仍被设备引用的内存。
        qWarning() << error;
        (void)m_state.release();
    }
}

bool PcmAudioOutput::start(const media::WaveAudioInfo& format, const QByteArray& pcm, QString* error)
{
    if (pcmDeviceCleanupFailed.load()) {
        if (error) *error = QStringLiteral("上次音频设备清理失败，请保存作品并重启应用后再试听。"); return false;
    }
    if (!stop(error)) return false;
    m_state->warning.clear();
    if (!media::supportedPcmFormat(format)
        || pcm.isEmpty() || pcm.size() > 32LL * 1024 * 1024 || pcm.size() % format.frameBytes != 0) {
        if (error) *error = QStringLiteral("PCM 试听参数或片段范围无效。");
        return false;
    }
#ifdef Q_OS_WIN
    QByteArray converted; media::PcmConversionStats stats; QString conversionError;
    if (!media::convertDevicePcm(pcm, format, &converted, &stats, &conversionError)) {
        if (error) *error = conversionError; return false;
    }
    const auto outputFormat = media::devicePcmFormat(format);
    m_state->warning = media::pcmConversionWarning(format, stats);
    WAVEFORMATEX native{};
    native.wFormatTag = WAVE_FORMAT_PCM;
    native.nChannels = static_cast<WORD>(format.channels);
    native.nSamplesPerSec = static_cast<DWORD>(format.sampleRate);
    native.wBitsPerSample = static_cast<WORD>(outputFormat.bitsPerSample);
    native.nBlockAlign = static_cast<WORD>(outputFormat.frameBytes);
    native.nAvgBytesPerSec = native.nSamplesPerSec * native.nBlockAlign;
    auto result = waveOutOpen(&m_state->device, WAVE_MAPPER, &native, 0, 0, CALLBACK_NULL);
    if (result == MMSYSERR_NOERROR) {
        m_state->pcm = std::move(converted);
        m_state->frameBytes = outputFormat.frameBytes;
        m_state->header = {};
        m_state->header.lpData = m_state->pcm.data();
        m_state->header.dwBufferLength = static_cast<DWORD>(m_state->pcm.size());
        result = waveOutPrepareHeader(m_state->device, &m_state->header, sizeof(WAVEHDR));
        m_state->prepared = result == MMSYSERR_NOERROR;
        if (m_state->prepared) result = waveOutWrite(m_state->device, &m_state->header, sizeof(WAVEHDR));
    }
    if (result != MMSYSERR_NOERROR) {
        QString cleanupError;
        stop(&cleanupError);
        if (error) *error = QStringLiteral("系统音频设备不可用或不支持此 PCM 格式（错误码 %1）。").arg(result) + cleanupError;
        return false;
    }
    m_state->timer.start();
    if (error) error->clear();
    return true;
#else
    if (error) *error = QStringLiteral("当前系统尚未配置 PCM 试听后端。");
    return false;
#endif
}

bool PcmAudioOutput::stop(QString* error)
{
    m_state->timer.stop();
#ifdef Q_OS_WIN
    if (m_state->device) {
        auto result = waveOutReset(m_state->device);
        if (result == MMSYSERR_NOERROR && m_state->prepared) {
            result = waveOutUnprepareHeader(m_state->device, &m_state->header, sizeof(WAVEHDR));
            if (result == MMSYSERR_NOERROR) m_state->prepared = false;
        }
        if (result == MMSYSERR_NOERROR) result = waveOutClose(m_state->device);
        if (result != MMSYSERR_NOERROR) {
            pcmDeviceCleanupFailed.store(true);
            if (error) *error = QStringLiteral("系统未完成试听设备清理（错误码 %1）；缓冲区已保留，不能启动新试听。").arg(result);
            return false;
        }
        m_state->device = nullptr;
        m_state->prepared = false;
        m_state->header = {};
    }
#endif
    m_state->pcm.clear();
    m_state->frameBytes = 0;
    if (error) error->clear();
    return true;
}
bool PcmAudioOutput::playing() const
{
#ifdef Q_OS_WIN
    return m_state->device && !(m_state->header.dwFlags & WHDR_DONE);
#else
    return false;
#endif
}
QString PcmAudioOutput::warning() const { return m_state->warning; }
qint64 PcmAudioOutput::playedFrames() const
{
#ifdef Q_OS_WIN
    if (m_state->device) {
        MMTIME time{};
        time.wType = TIME_SAMPLES;
        if (waveOutGetPosition(m_state->device, &time, sizeof(time)) == MMSYSERR_NOERROR) {
            if (time.wType == TIME_SAMPLES) return time.u.sample;
            if (time.wType == TIME_BYTES && m_state->frameBytes > 0) return time.u.cb / m_state->frameBytes;
        }
    }
#endif
    return 0;
}
} // 命名空间 sceneforge::platform
