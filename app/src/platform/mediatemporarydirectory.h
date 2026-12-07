#pragma once
#include <QString>
#include <atomic>
#include <functional>
#include <memory>

class QLockFile;
namespace sceneforge::platform {
QString mediaTemporaryRoot();
// 跨进程借用任务副本时校验登记和文件名；不取得所有权，不删除内容。
bool isMediaTemporaryFile(const QString& path, const QString& purpose, bool mustExist = true);

// 每个任务独占目录及相邻进程锁；所有内容只能是可重建的临时媒体。
class MediaTemporaryDirectory final {
public:
    explicit MediaTemporaryDirectory(const QString& purpose, const QString& root = mediaTemporaryRoot());
    ~MediaTemporaryDirectory();
    MediaTemporaryDirectory(const MediaTemporaryDirectory&) = delete;
    MediaTemporaryDirectory& operator=(const MediaTemporaryDirectory&) = delete;
    bool isValid() const { return !m_path.isEmpty(); }
    QString path() const { return m_path; }
    QString filePath(const QString& name) const;
private:
    QString m_root, m_path, m_id, m_purpose;
    std::unique_ptr<QLockFile> m_lock;
};

struct MediaTemporaryCleanupResult {
    int inspected = 0, removed = 0, active = 0, retained = 0;
    bool complete = false, cancelled = false;
    QString error;
};
// 不递归删除，不按名称或时间猜测归属；回调仅用于进度，运行于调用线程。
MediaTemporaryCleanupResult cleanupMediaTemporaryDirectories(const QString& root, const std::atomic_bool& cancelled,
    const std::function<void()>& progress = {});
}
