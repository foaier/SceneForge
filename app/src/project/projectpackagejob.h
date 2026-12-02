#pragma once

#include "projectpackageservice.h"
#include "projectpackagecontrol.h"
#include "../platform/trash.h"

#include <QObject>
#include <QVariantMap>
#include <atomic>
#include <memory>

class QThread;

namespace sceneforge::project {

struct PackageRestoreRequest final {
    QString packagePath;
    QString libraryRoot;
    QString projectName;
    QString manifestDigest;
    QString projectId;
};

struct PackageRestorePreviewRequest final {
    QString packagePath;
    QString libraryRoot;
    QString projectName;
};

struct PackageCreateRequest final {
    ProjectInfo project;
    QString packagePath;
    ProjectPackageContents contents;
    QString previewToken;
};

struct PackagePreviewRequest final {
    ProjectInfo project;
    ProjectPackageContents contents;
};

struct RemovalBackupRequest final {
    QString libraryRoot;
    QVariantMap preview;
    QString parentDirectory;
};

struct RemovalPreviewRequest final {
    QString libraryRoot;
    QString projectPath;
};

struct ProjectRemovalRequest final {
    QString libraryRoot;
    QVariantMap preview;
};

struct ProjectDuplicateRequest final {
    QString libraryRoot;
    QString projectPath;
};

// 管理单个资料包任务；工作线程只持有输入快照，不访问界面线程中的仓库。
class ProjectPackageJob final : public QObject {
    Q_OBJECT
public:
    explicit ProjectPackageJob(QObject* parent = nullptr, platform::TrashOperation trashOperation = {});
    ~ProjectPackageJob() override;
    bool start(const PackageRestoreRequest& request);
    bool start(const PackageRestorePreviewRequest& request);
    bool start(const PackageCreateRequest& request);
    bool start(const PackagePreviewRequest& request);
    bool start(const RemovalBackupRequest& request);
    bool start(const RemovalPreviewRequest& request);
    bool start(const ProjectRemovalRequest& request);
    bool start(const ProjectDuplicateRequest& request);
    bool cancel();
    bool busy() const;
    QVariantMap status() const;
    ProjectInfo restoredProject() const { return m_restored; }
    QString contentsNotice() const { return m_notice; }
    QString outputPath() const { return m_outputPath; }
    QVariantMap preview() const { return m_preview; }
signals:
    void changed();
    void finished();
private:
    struct Result final {
        bool succeeded = false;
        ProjectInfo project;
        QString notice;
        QString error;
        QString outputPath;
        QVariantMap preview;
    };
    using Work = std::function<void(const ProjectPackageControl&, Result*)>;
    enum class Operation { Preview, Create, Restore, Remove, Duplicate };
    bool startWork(Operation operation, const Work& work);
    Operation m_operation = Operation::Preview;
    QString m_action;
    QString m_outputPath;
    enum class Gate { Running, Cancelled, Publishing };
    QThread* m_thread = nullptr;
    std::shared_ptr<std::atomic<Gate>> m_gate;
    quint64 m_generation = 0;
    QString m_state = QStringLiteral("idle");
    QString m_phase;
    QString m_error;
    QString m_notice;
    int m_percent = 0;
    ProjectInfo m_restored;
    QVariantMap m_preview;
    platform::TrashOperation m_trashOperation;
};

} // 命名空间 sceneforge::project
