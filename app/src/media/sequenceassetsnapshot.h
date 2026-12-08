#pragma once
#include "../project/sequenceinputs.h"
#include "../project/projectinfo.h"
#include <atomic>
#include <memory>
#include <vector>

namespace sceneforge::media {
class VerifiedMediaSnapshot;
class VerifiedVisualSnapshot;
struct SequenceSnapshotLimits {
    qint64 maximumAssetBytes = 2LL * 1024 * 1024 * 1024;
    qint64 maximumTotalBytes = 8LL * 1024 * 1024 * 1024;
    int maximumAssets = 512;
};
// 一次任务的只读原件副本和来源上下文；不代表探测修订或解码/播放已通过。
// 文件操作须运行在后台任务中；析构统一释放临时副本，不删除作品原件。
class SequenceAssetSnapshot final {
public:
    SequenceAssetSnapshot();
    ~SequenceAssetSnapshot();
    SequenceAssetSnapshot(const SequenceAssetSnapshot&) = delete;
    SequenceAssetSnapshot& operator=(const SequenceAssetSnapshot&) = delete;
    bool prepare(const project::ProjectInfo& project, const project::ProjectDraft& draft, const QString& versionId,
        const std::atomic_bool& cancelled, QString* error, SequenceSnapshotLimits limits = {});
    bool matchesContext(const project::ProjectInfo& project, const project::ProjectDraft& current) const;
    bool verifyOriginals(const std::atomic_bool& cancelled, QString* error) const;
    bool isPrepared() const { return m_prepared; }
    const project::SequenceInputPlan& plan() const { return m_plan; }
    QString assetPath(const QString& assetId) const;
    QString imagePath(const QString& assetId) const;
    qint64 imageBytes() const;
private:
    bool m_prepared = false;
    QString m_root, m_projectId;
    project::SequenceInputPlan m_plan;
    std::vector<std::unique_ptr<VerifiedMediaSnapshot>> m_snapshots;
    std::vector<std::unique_ptr<VerifiedVisualSnapshot>> m_images;
};
} // 命名空间 sceneforge::media
