#pragma once
#include "speechgenerationjob.h"
#include "speechsettings.h"
#include "../platform/pcmaudiooutput.h"
#include <QObject>
#include <QThread>
#include <QTimer>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class SpeechGenerationController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList voices READ voices NOTIFY voicesChanged)
    Q_PROPERTY(QString defaultVoiceId READ defaultVoiceId NOTIFY settingsChanged)
    Q_PROPERTY(int defaultRate READ defaultRate NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap request READ request NOTIFY changed)
    Q_PROPERTY(bool previewReady READ previewReady NOTIFY changed)
    Q_PROPERTY(QVariantMap previewInfo READ previewInfo NOTIFY changed)
public:
    explicit SpeechGenerationController(project::ProjectController* projects, QObject* parent = nullptr);
    ~SpeechGenerationController() override;
    bool busy() const;
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QVariantList voices() const;
    QString defaultVoiceId() const;
    int defaultRate() const { return m_settings.rate; }
    QVariantMap request() const { return m_baseline; }
    bool previewReady() const { return bool(m_preview); }
    QVariantMap previewInfo() const;
    platform::NativeSpeechVoice voiceIdentity(const QString& id) const;
    bool generateConfirmedVoice(const platform::NativeSpeechVoice& voice, int rate, bool limitationsAcknowledged);
    Q_INVOKABLE bool refreshVoices();
    Q_INVOKABLE bool saveDefaults(const QString& voiceId, int rate);
    Q_INVOKABLE QVariantMap preferredVoice(const QString& characterId, const QString& language) const;
    Q_INVOKABLE bool prepare(const QString& lineId);
    Q_INVOKABLE bool generate(const QString& voiceId, int rate, bool limitationsAcknowledged);
    Q_INVOKABLE bool preview();
    Q_INVOKABLE bool retain(const QString& title);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void discard();
signals:
    void changed();
    void voicesChanged();
    void settingsChanged();
private:
    enum class Operation { Refresh, Generate, Read, Retain };
    void finish();
    void setState(const QString& status, const QString& message);
    bool current() const;
    bool begin(Operation operation);
    void cleanImported();
    project::ProjectController* m_projects;
    platform::PcmAudioOutput m_output;
    QTimer m_timeout;
    QThread* m_thread = nullptr;
    Operation m_operation = Operation::Refresh;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<platform::NativeSpeechVoices> m_voiceResult;
    std::shared_ptr<SpeechPreview> m_generated;
    std::shared_ptr<SpeechPreview> m_preview;
    std::shared_ptr<DialogueAudioJobResult> m_ioResult;
    QList<platform::NativeSpeechVoice> m_voices;
    SpeechSettings m_settings;
    QVariantMap m_baseline;
    QString m_lineId, m_projectId, m_episodeId, m_root, m_title;
    QString m_status = QStringLiteral("idle"), m_message;
    bool m_discardRequested = false;
    bool m_committing = false;
    bool m_timedOut = false;
};
}
