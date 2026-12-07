#pragma once
#include "dialogueaudiojob.h"
#include "../platform/pcmaudiooutput.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class DialogueAudioController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString activeLineId READ activeLineId NOTIFY changed)
public:
    explicit DialogueAudioController(project::ProjectController* projects, QObject* parent = nullptr);
    ~DialogueAudioController() override;
    bool busy() const;
    QString status() const;
    QString message() const;
    QString activeLineId() const;
    Q_INVOKABLE bool importRecording(const QString& lineId, const QUrl& source, const QString& title,
                                    const QString& description, const QString& rightsStatus, const QString& rightsEvidence);
    Q_INVOKABLE bool preview(const QString& lineId, const QString& candidateId);
    Q_INVOKABLE bool previewWhole(const QString& lineId, const QString& candidateId);
    Q_INVOKABLE bool previewSequence(const QString& language);
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    void finishJob();
    void setState(const QString& status, const QString& message);
    bool startPreview(const QString& lineId, const QString& candidateId, bool whole = false);
    project::ProjectController* m_projects;
    platform::PcmAudioOutput m_output;
    QTimer m_timeout;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<DialogueAudioJobResult> m_result;
    QVariantMap m_baseline;
    QVariantMap m_importFields;
    QList<QPair<QString, QString>> m_sequence;
    QString m_root;
    QString m_projectId;
    QString m_episodeId;
    QString m_lineId;
    QString m_status = QStringLiteral("idle");
    QString m_message;
    bool m_importing = false;
    bool m_timedOut = false;
};
} // 命名空间 sceneforge::media
