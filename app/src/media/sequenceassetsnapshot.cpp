#include "sequenceassetsnapshot.h"
#include "verifiedmediasnapshot.h"
#include "verifiedvisualsnapshot.h"
#include "../project/visualasset.h"
#include <algorithm>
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
        || limits.maximumAssets <= 0 || limits.maximumAssets > 512 || plan.assets.size() + plan.images.size() > limits.maximumAssets)
        return fail(error, QStringLiteral("序列原件数量或临时空间限额无效。"));
    qint64 total = 0;
    for (const auto& asset : plan.assets) {
        if (asset.fileSize > limits.maximumAssetBytes || asset.fileSize > limits.maximumTotalBytes - total)
            return fail(error, QStringLiteral("序列原件超出本次准备的临时空间上限。"));
        total += asset.fileSize;
    }
    for (const auto& asset : plan.images) {
        const auto path = project::visualAssetFile(canonicalRoot, asset, false); const auto size = QFileInfo(path).size();
        if (path.isEmpty() || size <= 0 || size > limits.maximumAssetBytes || size > limits.maximumTotalBytes - total)
            return fail(error, QStringLiteral("图片原件缺失、不安全或超过本次临时空间上限。"));
        total += size;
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
    std::vector<std::unique_ptr<VerifiedVisualSnapshot>> images;
    for (const auto& asset : plan.images) {
        auto snapshot = std::make_unique<VerifiedVisualSnapshot>();
        if (!snapshot->prepare(canonicalRoot, asset, std::min(limits.maximumAssetBytes, project::maximumVisualImageBytes), cancelled, error)) return false;
        images.push_back(std::move(snapshot));
    }
    for (const auto& snapshot : snapshots) {
        QString failure;
        if (!snapshot->verifyOriginal(cancelled, &failure))
            return fail(error, cancelled.load() ? QStringLiteral("序列原件准备已取消。") : failure);
    }
    for (const auto& snapshot : images) if (!snapshot->verifyOriginal(cancelled, error)) return false;
    // 图片原件可能在预检后变化；以成功封存的实际长度再次核对累计预算。
    total = 0;
    for (const auto& asset : plan.assets) total += asset.fileSize;
    for (const auto& snapshot : images) {
        if (snapshot->fileSize() > limits.maximumTotalBytes - total) return fail(error, QStringLiteral("图片副本超过累计空间上限。"));
        total += snapshot->fileSize();
    }
    if (cancelled.load()) return fail(error, QStringLiteral("序列原件准备已取消。"));
    m_root = canonicalRoot; m_projectId = project.id;
    m_plan = std::move(plan); m_snapshots = std::move(snapshots); m_images = std::move(images); m_prepared = true;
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
    for (const auto& snapshot : m_images) if (!snapshot->verifyOriginal(cancelled, error)) return false;
    return !cancelled.load() || fail(error, QStringLiteral("序列原件复核已取消。"));
}
QString SequenceAssetSnapshot::assetPath(const QString& assetId) const
{
    if (!m_prepared) return {};
    for (qsizetype index = 0; index < m_plan.assets.size(); ++index)
        if (m_plan.assets[index].id == assetId) return m_snapshots[static_cast<std::size_t>(index)]->path();
    return {};
}
QString SequenceAssetSnapshot::imagePath(const QString& assetId) const
{
    if (!m_prepared) return {};
    for (qsizetype i = 0; i < m_plan.images.size(); ++i)
        if (m_plan.images[i]["id"].toString() == assetId) return m_images[static_cast<std::size_t>(i)]->path();
    return {};
}
qint64 SequenceAssetSnapshot::imageBytes() const
{
    qint64 total = 0; if (!m_prepared) return total;
    for (const auto& image : m_images) total += image->fileSize();
    return total;
}
} // 命名空间 sceneforge::media
