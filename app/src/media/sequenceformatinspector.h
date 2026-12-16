#pragma once
#include <QObject>
#include <QThread>
#include <QVariantMap>
#include <QVariantList>
#include <atomic>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
// 后台核验版本的实际来源并展示规格差异；不修改作品或素材。
class SequenceFormatInspector final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QString checkedAt READ checkedAt NOTIFY changed)
public:
    explicit SequenceFormatInspector(project::ProjectController* projects, QObject* parent = nullptr, QString workerPath = {});
    ~SequenceFormatInspector() override;
    bool busy() const { return m_thread != nullptr; }
    QString status() const { return m_status; }
    QString message() const { return m_message; }
    QVariantList rows() const { return m_rows; }
    QString checkedAt() const { return m_checkedAt; }
    Q_INVOKABLE bool start(const QVariantMap& baseline, const QVariantMap& values);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
    Q_INVOKABLE QVariantList deliveryPresets() const;
    Q_INVOKABLE bool setDeliveryPresetEnabled(const QString& presetId, bool enabled);
    Q_INVOKABLE QString saveCustomDeliveryPreset(const QString& presetId, const QString& label,
        const QVariantMap& format, const QString& region, const QString& scene, const QString& contentType);
    Q_INVOKABLE void restoreDeliveryPresets();
    Q_INVOKABLE bool importLegacyDeliveryPresets();
    Q_INVOKABLE QVariantMap compareDelivery(const QVariantMap& baseline, const QVariantMap& values, const QString& presetId) const;
signals:
    void changed();
    void progressRequested(int completed, int total);
private:
    void invalidate();
    void finish();
    project::ProjectController* m_projects;
    QString m_worker, m_status = "idle", m_message, m_checkedAt;
    QVariantMap m_baseline;
    QVariantList m_rows;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    struct Result { bool success = false; QVariantList rows; QString error; };
    std::shared_ptr<Result> m_result;
    bool m_invalidated = false, m_discarded = false;
};
} // 命名空间 sceneforge::media
