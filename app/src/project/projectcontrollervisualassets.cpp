#include "projectcontroller.h"
#include "visualasset.h"
#include <QDateTime>
#include <QFileInfo>
#include <QJsonObject>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool same(const QVariantMap& a, const QVariantMap& b) { return !a.isEmpty() && QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
void metadataInto(QVariantMap& asset, const QVariantMap& input)
{
    for (const auto& key : {"source", "rightsStatus", "rightsNote", "status", "prompt", "service", "generatedAt"})
        if (input.contains(key)) asset.insert(key, input.value(key).toString());
}
}
QVariantMap ProjectController::visualReferenceSnapshot(const QString& referenceId) const
{
    for (const auto& value : visualReferences()) if (value.toMap().value("id") == referenceId)
        return {{"projectId", currentProjectId()}, {"episodeId", currentEpisodeId()}, {"reference", value}};
    return {};
}
QUrl ProjectController::visualImageUrl(const QString& referenceId, const QString& assetId) const
{
    const auto ref = visualReferenceSnapshot(referenceId).value("reference").toMap();
    for (const auto& value : ref.value("assets").toList()) {
        const auto asset = value.toMap();
        if (asset.value("id") != assetId) continue;
        const auto file = visualAssetFile(currentProjectPath(), asset);
        return file.isEmpty() ? QUrl() : QUrl::fromLocalFile(file);
    }
    return {};
}
bool ProjectController::importVisualImage(const QVariantMap& baseline, const QUrl& source, const QVariantMap& metadata)
{
    if (!ensureNoPackageTask()) return false;
    const auto refId = baseline.value("reference").toMap().value("id").toString();
    if (!same(visualReferenceSnapshot(refId), baseline) || !source.isLocalFile()) {
        setError(QStringLiteral("作品或视觉参考已变化，请重新打开图片窗口。")); return false;
    }
    auto* episode = selectedEpisode();
    auto ref = std::find_if(episode->visualReferences.begin(), episode->visualReferences.end(), [&](const auto& item) { return item.id == refId; });
    if (ref->assets.size() >= 200) { setError(QStringLiteral("每个参考最多 200 张图片。")); return false; }
    QVariantMap asset{{"source", QFileInfo(source.toLocalFile()).fileName()}, {"rightsStatus", "unknown"}, {"rightsNote", ""},
        {"status", "candidate"}, {"createdAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
    metadataInto(asset, metadata);
    QString error;
    if (!storeVisualImage(currentProjectPath(), source.toLocalFile(), &asset, &error)) { setError(error); return false; }
    ref->assets.append(asset);
    invalidateConfirmation(episode); clearError(); markDraftChanged();
    return persistDraftImmediately();
}
bool ProjectController::updateVisualImage(const QVariantMap& baseline, const QString& assetId, const QVariantMap& metadata)
{
    if (!ensureNoPackageTask()) return false;
    const auto refId = baseline.value("reference").toMap().value("id").toString();
    if (!same(visualReferenceSnapshot(refId), baseline)) { setError(QStringLiteral("图片或参考已变化，请重新核对。")); return false; }
    auto* episode = selectedEpisode();
    auto ref = std::find_if(episode->visualReferences.begin(), episode->visualReferences.end(), [&](const auto& item) { return item.id == refId; });
    auto assets = ref->assets;
    bool found = false;
    for (auto& value : assets) {
        auto asset = value.toMap();
        if (asset.value("id") != assetId) continue;
        metadataInto(asset, metadata); value = asset; found = true;
    }
    QString error;
    if (!found || !validateVisualAssets(QJsonArray::fromVariantList(assets), &error)) { setError(error.isEmpty() ? QStringLiteral("图片不存在。") : error); return false; }
    ref->assets = assets;
    invalidateConfirmation(episode); clearError(); markDraftChanged(); return persistDraftImmediately();
}
bool ProjectController::removeVisualImage(const QVariantMap& baseline, const QString& assetId)
{
    if (!ensureNoPackageTask()) return false;
    const auto refId = baseline.value("reference").toMap().value("id").toString();
    if (!same(visualReferenceSnapshot(refId), baseline)) { setError(QStringLiteral("图片或参考已变化，请重新核对。")); return false; }
    auto* episode = selectedEpisode();
    auto ref = std::find_if(episode->visualReferences.begin(), episode->visualReferences.end(), [&](const auto& item) { return item.id == refId; });
    const auto index = std::find_if(ref->assets.begin(), ref->assets.end(), [&](const auto& value) { return value.toMap().value("id") == assetId; });
    if (index == ref->assets.end()) { setError(QStringLiteral("图片不存在。")); return false; }
    ref->assets.erase(index);
    // 文件可能被复制的参考使用；只解除本参考记录，原件不从磁盘自动删除。
    invalidateConfirmation(episode); clearError(); markDraftChanged(); return persistDraftImmediately();
}
bool ProjectController::recoverVisualImage(const QVariantMap& baseline, const QString& assetId, const QUrl& source)
{
    if (!ensureNoPackageTask()) return false;
    const auto refId = baseline.value("reference").toMap().value("id").toString();
    if (!same(visualReferenceSnapshot(refId), baseline) || !source.isLocalFile()) { setError(QStringLiteral("作品或参考已变化。")); return false; }
    for (const auto& value : baseline.value("reference").toMap().value("assets").toList()) {
        auto asset = value.toMap();
        if (asset.value("id") != assetId) continue;
        QString error;
        if (!storeVisualImage(currentProjectPath(), source.toLocalFile(), &asset, &error)) { setError(error); return false; }
        clearError(); emit draftChanged(); return true;
    }
    setError(QStringLiteral("图片记录不存在。")); return false;
}
} // 命名空间 sceneforge::project
