#pragma once
#include "dialogueaudiojob.h"
#include "soundmixjob.h"
#include "../platform/pcmaudiooutput.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class SoundAudioController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap mixReport READ mixReport NOTIFY changed)
public:
    explicit SoundAudioController(project::ProjectController* projects, QObject* parent = nullptr);
    ~SoundAudioController() override;
    bool busy() const;
    QString status() const;
    QString message() const;
    QVariantMap mixReport() const;
    Q_INVOKABLE bool importRecording(const QString& cueId, const QUrl& source, const QString& title,
        const QString& description, const QString& rightsStatus, const QString& rightsEvidence);
    Q_INVOKABLE bool preview(const QString& cueId, const QString& candidateId, bool whole = false);
    Q_INVOKABLE bool previewMix(const QVariantMap& baseline, double firstSeconds = 0, double endSeconds = -1);
    Q_INVOKABLE void clearMixReport();
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    void setState(const QString& status, const QString& message);
    bool begin(const QVariantMap& baseline, const QString& cueId, const QString& mode);
    void launch(const QString& message);
    void finishJob();
    QVariantMap currentSnapshot() const;
    void discard();
    project::ProjectController* m_projects;
    platform::PcmAudioOutput m_output;
    QTimer m_timeout;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<DialogueAudioJobResult> m_audio;
    std::shared_ptr<SoundMixPlaybackResult> m_mix;
    qint64 m_mixFirstFrame = 0;
    QString m_root, m_cueId, m_mode;
    QVariantMap m_baseline, m_fields, m_report;
    QString m_status = QStringLiteral("idle"), m_message;
    bool m_timedOut = false;
};
}
