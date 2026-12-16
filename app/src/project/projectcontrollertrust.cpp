#include "projectcontroller.h"
#include "trustcatalog.h"
#include "../media/contentcredentials.h"
#include <QDateTime>

namespace sceneforge::project {
QObject* ProjectController::credentialInspector() const
{
    auto* owner = const_cast<ProjectController*>(this);
    auto* existing = owner->findChild<media::ContentCredentialController*>(QStringLiteral("credentialInspector"), Qt::FindDirectChildrenOnly);
    if (existing) return existing;
    auto* controller = new media::ContentCredentialController(owner, owner); controller->setObjectName("credentialInspector"); return controller;
}

bool ProjectController::saveTrustCredential(const QVariantMap& baseline, const QVariantMap& result)
{
    if (!ensureNoPackageTask()) return false;
    const auto key = baseline.value("key").toString(); const auto current = trustAssetSnapshot(key);
    if (!current.value("ready").toBool() || current.value("projectId") != baseline.value("projectId")
        || current.value("snapshotDigest") != baseline.value("snapshotDigest")) {
        setError(QStringLiteral("来源对象或作品在凭证检查期间发生变化，请重新检查。")); return false;
    }
    QString error; const auto previous = m_repository.trustRecords("trust_credential", &error).value(key).toMap();
    if (!error.isEmpty() || !m_repository.appendTrustRecord("trust_credential", key, result, previous.value("recordId").toString(), &error)) {
        setError(error); return false;
    }
    clearError(); emit historyChanged(); return true;
}
QVariantList ProjectController::trustAssets() const
{
    if (!hasOpenProject()) return {};
    QString error; const auto records = m_repository.trustRecords("trust_rights", &error);
    if (!error.isEmpty()) return {QVariantMap{{"key", ""}, {"title", error}, {"status", "error"}}};
    const auto catalog = m_repository.trustCatalog(m_draft, &error);
    if (!error.isEmpty()) return {QVariantMap{{"key", ""}, {"title", error}, {"status", "error"}}};
    QVariantList result;
    for (auto it = catalog.begin(); it != catalog.end(); ++it) {
        auto item = it.value().toMap();
        const auto values = records.value(it.key()).toMap().value("data", defaultTrustRights()).toMap();
        auto status = values.value("status", "pending").toString();
        const auto expiry = QDate::fromString(values.value("validUntil").toString(), Qt::ISODate);
        if (status != "unusable" && expiry.isValid() && expiry < QDate::currentDate()) status = "expired";
        item.insert("status", status); item.insert("userDeclaration", values); result.append(item);
    }
    return result;
}

QVariantMap ProjectController::trustAssetSnapshot(const QString& key) const
{
    if (!hasOpenProject()) return {{"ready", false}, {"error", QStringLiteral("请先打开作品。")}};
    QString error;
    const auto records = m_repository.trustRecords("trust_rights", &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto acks = m_repository.trustRecords("trust_ack", &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto catalog = m_repository.trustCatalog(m_draft, &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    auto asset = assessTrustAsset(key, catalog, records);
    if (asset.isEmpty()) return {{"ready", false}, {"error", QStringLiteral("所选来源对象已不存在，请刷新列表。")}};
    asset.insert("basisDigest", trustDigest(QVariantMap{{"projectId", currentProjectId()}, {"sources", asset.value("basisDigest")}}));
    const auto ack = acks.value(key).toMap();
    asset.insert("reviewRecordId", ack.value("recordId"));
    asset.insert("needsReview", ack.value("data").toMap().value("basisDigest") != asset.value("basisDigest"));
    const auto credentials = m_repository.trustRecords("trust_credential", &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    asset.insert("credential", credentials.value(key).toMap().value("data"));
    // 包含引用关系，正在编辑时新增引用也须先重新查看影响范围。
    return {{"ready", true}, {"projectId", currentProjectId()}, {"key", key}, {"asset", asset},
        {"snapshotDigest", trustDigest(QVariantMap{{"asset", asset}, {"catalog", catalog}})}};
}

bool ProjectController::saveTrustRights(const QVariantMap& baseline, const QVariantMap& values)
{
    if (!ensureNoPackageTask()) return false;
    const auto key = baseline.value("key").toString();
    const auto current = trustAssetSnapshot(key);
    if (!current.value("ready").toBool() || !baseline.value("ready").toBool()
        || baseline.value("projectId") != currentProjectId() || baseline.value("snapshotDigest") != current.value("snapshotDigest")) {
        setError(QStringLiteral("作品、来源资料或引用已变化，请重新查看后保存。")); return false;
    }
    QString error; const auto records = m_repository.trustRecords("trust_rights", &error);
    if (!error.isEmpty()) { setError(error); return false; }
    const auto catalog = m_repository.trustCatalog(m_draft, &error);
    if (!error.isEmpty() || !validateTrustRights(values, key, catalog, records, &error)) {
        setError(error); return false;
    }
    const auto old = current.value("asset").toMap();
    if (trustDigest(values) == trustDigest(old.value("userDeclaration"))) { clearError(); return true; }
    if (!m_repository.appendTrustRecord("trust_rights", key, values, old.value("recordId").toString(), &error)) {
        setError(error); return false;
    }
    clearError(); emit draftChanged(); emit historyChanged(); return true;
}

bool ProjectController::acknowledgeTrustAsset(const QVariantMap& baseline)
{
    if (!ensureNoPackageTask()) return false;
    const auto key = baseline.value("key").toString(); const auto current = trustAssetSnapshot(key);
    if (!current.value("ready").toBool() || baseline.value("projectId") != currentProjectId()
        || baseline.value("snapshotDigest") != current.value("snapshotDigest")) {
        setError(QStringLiteral("来源或权利依据已变化，请重新检查；未记录旧确认。")); return false;
    }
    const auto asset = current.value("asset").toMap(); QString error;
    const QVariantMap review{{"basisDigest", asset.value("basisDigest")},
        {"meaning", "user_review_not_rights_verification"}, {"reviewedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
    if (!m_repository.appendTrustRecord("trust_ack", key, review, asset.value("reviewRecordId").toString(), &error)) {
        setError(error); return false;
    }
    clearError(); emit draftChanged(); emit historyChanged(); return true;
}

QVariantMap ProjectController::trustHistory(const QString& key, int offset) const
{
    QString error; auto rows = m_repository.trustRecordHistory(key, offset, &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const bool more = rows.size() > 100; if (more) rows.removeLast();
    return {{"ready", true}, {"records", rows}, {"hasMore", more}, {"nextOffset", offset + rows.size()}};
}
}
