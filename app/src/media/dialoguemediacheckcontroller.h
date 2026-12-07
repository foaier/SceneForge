#pragma once
#include "dialoguemediacheckjob.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class DialogueMediaCheckController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(QVariantMap comparison READ comparison NOTIFY changed)
public:
    explicit DialogueMediaCheckController(project::ProjectController* projects, QObject* parent = nullptr);
    ~DialogueMediaCheckController() override;
    bool busy() const { return m_thread != nullptr; }
    QString message() const { return m_message; }
    QVariantMap report() const { return m_report; }
    QVariantMap comparison() const { return m_comparison; }
    Q_INVOKABLE QVariantMap context(const QString& lineId, const QString& candidateId) const;
    Q_INVOKABLE bool start(const QString& lineId, const QString& candidateId, const QString& videoId,
                           const QString& subtitleId, bool subtitleScopeConfirmed);
    Q_INVOKABLE bool compareSubtitle(int cueIndex, bool explicitlySelected);
    Q_INVOKABLE bool saveSelection(bool explicitlyConfirmed);
    Q_INVOKABLE bool recheckSaved(const QString& lineId, const QString& candidateId);
    Q_INVOKABLE bool removeSaved(const QString& lineId, const QString& candidateId,
                                const QVariantMap& expectedLink, bool explicitlyConfirmed);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
    void selectionSaved();
private:
    void finish();
    void contextChanged();
    project::ProjectController* m_projects;
    QTimer m_timeout;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<DialogueMediaCheckResult> m_result;
    QVariantMap m_baseline, m_report, m_comparison;
    QString m_lineId, m_candidateId, m_message;
    bool m_timedOut = false;
    QString m_action;
    QVariantMap m_selectedCue;
};
} // 命名空间 sceneforge::media
