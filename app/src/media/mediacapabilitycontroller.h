#pragma once
#include "mediacompatibility.h"
#include <QObject>
#include <QThread>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
// 只读检查登记素材：列出容器流，再单独核验选定流与当前剪辑的兼容性。
class MediaCapabilityController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString checkedAt READ checkedAt NOTIFY changed)
    Q_PROPERTY(QVariantList streams READ streams NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(QVariantList matrix READ matrix CONSTANT)
public:
    explicit MediaCapabilityController(project::ProjectController* projects, QObject* parent = nullptr, QString workerPath = {});
    ~MediaCapabilityController() override;
    bool busy() const { return m_thread != nullptr; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QString checkedAt() const { return m_checkedAt; }
    QVariantList streams() const { return m_streams; }
    QVariantMap report() const { return m_report; }
    QVariantList matrix() const { return mediaSupportMatrix(); }
    Q_INVOKABLE QVariantList assets(const QVariantMap& baseline) const;
    Q_INVOKABLE bool inspect(const QVariantMap& baseline, const QString& assetId, int streamIndex);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
private:
    void invalidate();
    void finish();
    project::ProjectController* m_projects;
    QString m_worker, m_status = "idle", m_message, m_checkedAt;
    QVariantMap m_baseline, m_report;
    QVariantList m_streams;
    QThread* m_thread = nullptr;
    bool m_invalidated = false, m_discarded = false;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    struct Result { bool success = false; QVariantList streams; QVariantMap report; QString error; };
    std::shared_ptr<Result> m_result;
};
} // 命名空间 sceneforge::media
