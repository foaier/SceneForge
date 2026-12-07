#include "projectcontroller.h"
#include <QJsonObject>
#include <QUuid>
#include <algorithm>
namespace sceneforge::project {
namespace {
bool same(const QVariantMap& a, const QVariantMap& b) { return !a.isEmpty() && QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
}
QVariantList ProjectController::voiceAuthorizations() const
{
    QVariantList result;
    for (const auto& record : m_draft.voiceAuthorizations) {
        auto view = voiceAuthorizationMap(record); view.insert("assessment", evaluateVoiceAuthorization(record, {}, false));
        view.insert("assets", voiceAuthorizationAssets(m_draft, record)); result.append(view);
    }
    return result;
}
QVariantMap ProjectController::voiceAuthorizationSnapshot(const QString& id) const
{
    if (!hasOpenProject()) return {};
    const auto it = std::find_if(m_draft.voiceAuthorizations.cbegin(), m_draft.voiceAuthorizations.cend(), [&](const auto& r) { return r.id == id; });
    if (!id.isEmpty() && it == m_draft.voiceAuthorizations.cend()) return {};
    return {{"projectId", currentProjectId()}, {"record", it == m_draft.voiceAuthorizations.cend() ? QVariantMap{} : voiceAuthorizationMap(*it)}};
}
bool ProjectController::saveVoiceAuthorization(const QVariantMap& baseline, const QVariantMap& terms)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("record").toMap().value("id").toString();
    if (!same(baseline, voiceAuthorizationSnapshot(id))) { setError(QStringLiteral("作品或声音授权已变化，请刷新；草稿尚未保存。")); return false; }
    auto candidate = m_draft;
    auto it = std::find_if(candidate.voiceAuthorizations.begin(), candidate.voiceAuthorizations.end(), [&](const auto& r) { return r.id == id; });
    if (it == candidate.voiceAuthorizations.end()) {
        candidate.voiceAuthorizations.append({QUuid::createUuid().toString(QUuid::WithoutBraces), terms, {}, {}, {}, {}, {}});
    } else if (it->terms != terms) {
        it->terms = terms; it->confirmedDigest.clear(); it->confirmedAt.clear();
    }
    // 内容变更必须重新确认；改回旧值也不会自动恢复授权，撤销标记不能借编辑清除。
    return commitAudioDraft(std::move(candidate), QStringLiteral("声音授权草稿已保存，请单独确认授权范围。"));
}
bool ProjectController::confirmVoiceAuthorization(const QVariantMap& baseline, bool explicitlyConfirmed)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("record").toMap().value("id").toString();
    if (id.isEmpty() || !explicitlyConfirmed || !same(baseline, voiceAuthorizationSnapshot(id))) {
        setError(QStringLiteral("请重新查看当前范围并单独确认本人或已获授权的声音使用关系。")); return false;
    }
    auto candidate = m_draft;
    auto it = std::find_if(candidate.voiceAuthorizations.begin(), candidate.voiceAuthorizations.end(), [&](const auto& r) { return r.id == id; });
    it->confirmedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    it->confirmedDigest = voiceAuthorizationDigest(it->terms); it->revokedAt.clear(); it->revocationReason.clear();
    const auto check = evaluateVoiceAuthorization(*it, {}, false);
    if (!check.value("allowed").toBool()) { setError(check.value("message").toString()); return false; }
    return commitAudioDraft(std::move(candidate), QStringLiteral("已记录用户确认；此操作不会创建克隆声音，也不授予外部服务访问权限。"));
}
bool ProjectController::revokeVoiceAuthorization(const QVariantMap& baseline, const QString& reason)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("record").toMap().value("id").toString();
    if (id.isEmpty() || reason.trimmed().isEmpty() || reason.size() > 4000 || !same(baseline, voiceAuthorizationSnapshot(id))) {
        setError(QStringLiteral("授权记录已变化或缺少撤销说明，请刷新后重试。")); return false;
    }
    auto candidate = m_draft;
    auto it = std::find_if(candidate.voiceAuthorizations.begin(), candidate.voiceAuthorizations.end(), [&](const auto& r) { return r.id == id; });
    it->revokedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); it->revocationReason = reason.trimmed();
    return commitAudioDraft(std::move(candidate), QStringLiteral("授权已撤销；关联资产保留并标记待复核，外部副本不会因此删除。"));
}
bool ProjectController::linkVoiceAuthorizationAsset(const QVariantMap& baseline, const QString& assetId, bool remove)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("record").toMap().value("id").toString();
    if (id.isEmpty() || !same(baseline, voiceAuthorizationSnapshot(id)) || std::none_of(m_draft.mediaAssets.cbegin(), m_draft.mediaAssets.cend(),
        [&](const auto& asset) { return asset.id == assetId && asset.mediaType == "audio"; })) {
        setError(QStringLiteral("授权或声音资产已变化，请刷新后重试。")); return false;
    }
    auto candidate = m_draft;
    auto it = std::find_if(candidate.voiceAuthorizations.begin(), candidate.voiceAuthorizations.end(), [&](const auto& r) { return r.id == id; });
    it->assetLinks.removeIf([&](const auto& value) { return value.toMap().value("assetId") == assetId; });
    if (!remove) it->assetLinks.append(QVariantMap{{"assetId", assetId}, {"scopeDigest", voiceAuthorizationDigest(it->terms)},
        {"linkedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}});
    return commitAudioDraft(std::move(candidate), remove ? QStringLiteral("已移除授权关联，音频原件保持不变。") : QStringLiteral("已记录所选音频与当前授权范围的关联，请检查实际使用条件。"));
}
QVariantMap ProjectController::checkVoiceAuthorization(const QString& id, const QString& purpose, bool commercial) const
{
    if (!QStringList{"dialogue", "narration", "music", "effect", "lipsync"}.contains(purpose))
        return {{"allowed", false}, {"status", "invalid_purpose"}, {"message", QStringLiteral("请明确选择本次声音使用用途。")}};
    const auto it = std::find_if(m_draft.voiceAuthorizations.cbegin(), m_draft.voiceAuthorizations.cend(), [&](const auto& r) { return r.id == id; });
    if (it == m_draft.voiceAuthorizations.cend()) return {{"allowed", false}, {"status", "missing"}, {"message", QStringLiteral("声音授权记录不存在。")}};
    return evaluateVoiceAuthorization(*it, purpose, commercial);
}
}
