#pragma once
#include <QObject>
#include <QThread>
#include <QVariantMap>
#include <atomic>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
QVariantMap inspectContentCredential(const QString& path, const QString& expectedSha256,
    const QString& tool, const std::atomic_bool& cancelled);
class ContentCredentialController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantMap result READ result NOTIFY changed)
public:
    explicit ContentCredentialController(project::ProjectController* projects, QObject* parent = nullptr);
    ~ContentCredentialController() override;
    bool busy() const { return m_thread != nullptr; }
    QVariantMap result() const { return m_result; }
    Q_INVOKABLE bool inspect(const QString& key);
    Q_INVOKABLE void cancel();
signals:
    void changed();
private:
    project::ProjectController* m_projects;
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    QVariantMap m_result;
};
}
