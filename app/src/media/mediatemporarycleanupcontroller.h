#pragma once
#include "../platform/mediatemporarydirectory.h"
#include <QObject>
#include <QThread>
#include <QVariantMap>

namespace sceneforge::media {
class MediaTemporaryCleanupController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
public:
    explicit MediaTemporaryCleanupController(const QString& root = platform::mediaTemporaryRoot(), QObject* parent = nullptr);
    ~MediaTemporaryCleanupController() override;
    bool busy() const { return m_thread != nullptr; }
    QString message() const { return m_message; }
    QVariantMap report() const { return m_report; }
    Q_INVOKABLE bool start();
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    QString m_root, m_message;
    QVariantMap m_report;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<platform::MediaTemporaryCleanupResult> m_result;
};
}
