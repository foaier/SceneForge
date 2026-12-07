#pragma once
#include "dialoguemediabatchplan.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <memory>

namespace sceneforge::media {
class DialogueMediaBatchController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool prepared READ prepared NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
public:
    explicit DialogueMediaBatchController(project::ProjectController* projects, QObject* parent = nullptr);
    ~DialogueMediaBatchController() override;
    bool busy() const { return m_thread != nullptr; }
    bool prepared() const { return m_prepared; }
    QString message() const { return m_message; }
    QVariantList rows() const { return m_rows; }
    QVariantMap summary() const;
    Q_INVOKABLE bool prepare(const QString& language, bool signalOnly = false);
    Q_INVOKABLE bool prepareSubtitles(const QString& language);
    Q_INVOKABLE bool selectSubtitleVideo(const QString& rowId, const QString& videoId);
    Q_INVOKABLE bool start(bool explicitlyConfirmed);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
    void progressReady(int index, const QVariantMap& row);
private:
    void contextChanged();
    void finish();
    bool preparePlan(const QString& language, bool signalOnly, bool formalSubtitles);
    DialogueMediaBatchPlan currentPlan() const;
    void replaceRows();
    project::ProjectController* m_projects;
    DialogueMediaBatchPlan m_plan;
    QVariantList m_rows;
    QString m_language, m_message;
    QTimer m_timeout;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<DialogueMediaBatchResult> m_result;
    bool m_prepared = false, m_invalidated = false, m_timedOut = false;
    bool m_finalVerificationComplete = false, m_finished = false, m_wasCancelled = false;
    bool m_signalOnly = false;
    bool m_formalSubtitles = false;
    QVariantMap m_videoByShot;
};
} // 命名空间 sceneforge::media
