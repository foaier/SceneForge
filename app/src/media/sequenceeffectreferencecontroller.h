#pragma once
#include "sequenceeffectreferencejob.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
// 未保存效果的单帧参照。当前形状编辑不影响输入身份；前置效果或原生帧变化立即使旧图失效。
class SequenceEffectReferenceController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool selected READ selected NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString imageSource READ imageSource NOTIFY changed)
    Q_PROPERTY(QString requestKey READ requestKey NOTIFY changed)
    Q_PROPERTY(QVariantMap compatibility READ compatibility NOTIFY changed)
public:
    explicit SequenceEffectReferenceController(project::ProjectController* projects, QObject* parent = nullptr,
        SequenceEffectReferenceWorkers workers = {});
    ~SequenceEffectReferenceController() override;
    bool busy() const { return m_thread != nullptr; }
    bool selected() const { return !m_key.isEmpty(); }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QString imageSource() const { return m_image; }
    QString requestKey() const { return m_key; }
    QVariantMap compatibility() const { return m_compatibility; }
    Q_INVOKABLE bool select(const QVariantMap& baseline, const QString& clipId, const QString& effectId,
        const QVariantList& effects, double sourceFrame);
    Q_INVOKABLE bool start();
    Q_INVOKABLE bool confirmLimited(const QString& digest, bool accepted);
    Q_INVOKABLE QVariantMap sampleColor(const QString& requestKey, double x, double y, double width, double height) const;
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
signals:
    void changed();
private:
    bool startWithConsent(const QString& consent);
    void contextChanged();
    void finish();
    project::ProjectController* m_projects;
    SequenceEffectReferenceWorkers m_workers;
    QVariantMap m_baseline, m_compatibility;
    project::EditSequenceDraft m_reference;
    QString m_key, m_runningKey, m_image, m_status = "idle", m_message;
    bool m_timedOut = false;
    QThread* m_thread = nullptr;
    QTimer m_timeout;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<SequenceEffectReferenceResult> m_result;
};
} // 命名空间 sceneforge::media
