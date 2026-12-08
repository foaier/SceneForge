#pragma once
#include "sequencemotionjob.h"
#include "../project/sequencemotiontrack.h"
#include <QObject>
#include <QThread>
#include <QTimer>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
// 分析只产生候选；采用时返回待保存效果，仍由既有差异确认和事务写入作品。
class SequenceMotionController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool selected READ selected NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString requestKey READ requestKey NOTIFY changed)
    Q_PROPERTY(QVariantMap compatibility READ compatibility NOTIFY changed)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
public:
    explicit SequenceMotionController(project::ProjectController* projects, QObject* parent = nullptr, SequenceMotionWorkers workers = {});
    ~SequenceMotionController() override;
    bool busy() const { return m_thread != nullptr; }
    bool selected() const { return !m_key.isEmpty(); }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QString requestKey() const { return m_key; }
    QVariantMap compatibility() const { return m_compatibility; }
    QVariantMap summary() const;
    Q_INVOKABLE bool select(const QVariantMap& baseline, const QString& clipId, const QString& effectId,
        const QVariantList& effects, const QVariantMap& options);
    Q_INVOKABLE bool start();
    Q_INVOKABLE bool confirmLimited(const QString& digest, bool accepted);
    Q_INVOKABLE QVariantMap observation(const QString& requestKey, double frame) const;
    Q_INVOKABLE QVariantMap inspectStored(const QVariantMap& baseline, const QString& clipId, const QString& effectId,
        const QVariantList& effects, double frame) const;
    Q_INVOKABLE QVariantMap adopt(const QString& requestKey, const QVariantList& currentEffects, bool acceptPartial, bool resetSeedMask = false) const;
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
signals:
    void changed();
private:
    bool startWithConsent(const QString& consent);
    void contextChanged();
    void finish();
    project::ProjectController* m_projects;
    SequenceMotionWorkers m_workers;
    QVariantMap m_baseline, m_compatibility;
    project::EditSequenceDraft m_input;
    project::SequenceMotionTrack m_track;
    QString m_key, m_runningKey, m_clipId, m_effectId, m_status = "idle", m_message;
    int m_maximumDimension = 640;
    bool m_timedOut = false;
    QThread* m_thread = nullptr;
    QTimer m_timeout;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<SequenceMotionOutcome> m_outcome;
};
}
