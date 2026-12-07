#pragma once

#include "../media/waveaudio.h"
#include <QObject>
#include <memory>

namespace sceneforge::platform {
// 小范围只读试听的系统输出适配，不承担解码、混音或专业时间线渲染。
class PcmAudioOutput final : public QObject {
    Q_OBJECT
public:
    explicit PcmAudioOutput(QObject* parent = nullptr);
    ~PcmAudioOutput() override;
    bool start(const media::WaveAudioInfo& format, const QByteArray& pcm, QString* error);
    bool stop(QString* error = nullptr);
    bool playing() const;
    qint64 playedFrames() const;
    QString warning() const;
signals:
    void finished();
    void failed(const QString& message);
private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // 命名空间 sceneforge::platform
