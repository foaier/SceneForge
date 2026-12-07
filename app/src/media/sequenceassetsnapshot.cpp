#include "sequenceassetsnapshot.h"
#include "verifiedmediasnapshot.h"
#include <QFileInfo>
#include <QUuid>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
}
SequenceAssetSnapshot::SequenceAssetSnapshot() = default;
SequenceAssetSnapshot::~SequenceAssetSnapshot() = default;
bool SequenceAssetSnapshot::prepare(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& versionId, const std::atomic_bool& cancelled, QString* error, SequenceSnapshotLimits limits)
{
    if (error) error->clear();
    if (m_prepared) return fail(error, QStringLiteral("本次序列原件已封存，请为新任务创建独立快照。"));
    if (cancelled.load()) return fail(error, QStringLiteral("序列原件准备已取消。"));
    const auto canonicalRoot = QFileInfo(project.path).canonicalFilePath();
    if (QUuid::fromString(project.id).isNull() || canonicalRoot.isEmpty() || !QFileInfo(canonicalRoot).isDir())
        return fail(error, QStringLiteral("作品身份无效或原件目录不存在。"));
    project::SequenceInputPlan plan;
    if (!project::collectSequenceInputs(draft, versionId, &plan, error)) return false;
    if (limits.maximumAssetBytes <= 0 || limits.maximumAssetBytes > 2LL * 1024 * 1024 * 1024
        || limits.maximumTotalBytes <= 0 || limits.maximumTotalBytes > 8LL * 1024 * 1024 * 1024
        || limits.maximumAssets <= 0 || limits.maximumAssets > 512 || plan.assets.size() > limits.maximumAssets)
        return fail(error, QStringLiteral("序列原件数量或临时空间限额无效。"));
    qint64 total = 0;
    for (const auto& asset : plan.assets) {
        if (asset.fileSize > limits.maximumAssetBytes || asset.fileSize > limits.maximumTotalBytes - total)
            return fail(error, QStringLiteral("序列原件超出本次准备的临时空间上限。"));
        total += asset.fileSize;
    }
    // 先按唯一资产封存，再复核所有原件；失败时本地候选析构，不能发布部分快照。
    std::vector<std::unique_ptr<VerifiedMediaSnapshot>> snapshots;
    for (const auto& asset : plan.assets) {
        auto snapshot = std::make_unique<VerifiedMediaSnapshot>();
        QString failure;
        if (!snapshot->prepare(canonicalRoot, asset, limits.maximumAssetBytes, cancelled, &failure))
            return fail(error, cancelled.load() ? QStringLiteral("序列原件准备已取消。") : failure);
        snapshots.push_back(std::move(snapshot));
    }
    for (const auto& snapshot : snapshots) {
        QString failure;
        if (!snapshot->verifyOriginal(cancelled, &failure))
            return fail(error, cancelled.load() ? QStringLiteral("序列原件准备已取消。") : failure);
    }
    if (cancelled.load()) return fail(error, QStringLiteral("序列原件准备已取消。"));
    m_root = canonicalRoot; m_projectId = project.id;
    m_plan = std::move(plan); m_snapshots = std::move(snapshots); m_prepared = true;
    return true;
}
bool SequenceAssetSnapshot::matchesContext(const project::ProjectInfo& project, const project::ProjectDraft& current) const
{
    if (!m_prepared || project.id != m_projectId || QFileInfo(project.path).canonicalFilePath() != m_root) return false;
    project::SequenceInputPlan plan; QString error;
    return project::collectSequenceInputs(current, m_plan.sequence.versionId, &plan, &error)
        && plan.contextDigest == m_plan.contextDigest;
}
bool SequenceAssetSnapshot::verifyOriginals(const std::atomic_bool& cancelled, QString* error) const
{
    if (error) error->clear();
    if (!m_prepared) return fail(error, QStringLiteral("序列原件尚未完成准备。"));
    if (cancelled.load()) return fail(error, QStringLiteral("序列原件复核已取消。"));
    for (const auto& snapshot : m_snapshots) {
        QString failure;
        if (!snapshot->verifyOriginal(cancelled, &failure))
            return fail(error, cancelled.load() ? QStringLiteral("序列原件复核已取消。") : failure);
    }
    return !cancelled.load() || fail(error, QStringLiteral("序列原件复核已取消。"));
}
QString SequenceAssetSnapshot::assetPath(const QString& assetId) const
{
    if (!m_prepared) return {};
    for (qsizetype index = 0; index < m_plan.assets.size(); ++index)
        if (m_plan.assets[index].id == assetId) return m_snapshots[static_cast<std::size_t>(index)]->path();
    return {};
}
} // 命名空间 sceneforge::media
