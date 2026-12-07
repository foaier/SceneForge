#include "voiceauthorization.h"
#include "projectdraft.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool fail(QString* error, const QString& text) { if (error) *error = text; return false; }
bool utcTime(const QString& value) { const auto date = QDateTime::fromString(value, Qt::ISODateWithMs); return value.endsWith('Z') && date.isValid(); }
bool validDigest(const QString& value)
{ return value.size() == 64 && std::all_of(value.begin(), value.end(), [](QChar c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }); }
bool validTerms(const QVariantMap& terms, QString* error)
{
    const auto defaults = defaultVoiceAuthorizationTerms();
    if (terms.size() != defaults.size()) return fail(error, QStringLiteral("声音授权字段不完整或包含未知字段。"));
    for (auto it = defaults.cbegin(); it != defaults.cend(); ++it)
        if (terms.value(it.key()).metaType() != it.value().metaType()) return fail(error, QStringLiteral("声音授权字段类型无效。"));
    for (const auto& key : {"name", "owner", "relationship", "source", "evidence", "usageScope", "expiresAt", "commercialRights"})
        if (terms.value(key).toString().size() > 4000) return fail(error, QStringLiteral("声音授权说明过长。"));
    if (terms.value("name").toString().trimmed().isEmpty() || terms.value("name").toString().size() > 200
        || !QStringList{"unknown", "self", "licensed"}.contains(terms.value("relationship").toString())
        || !QStringList{"unknown", "allowed", "disallowed"}.contains(terms.value("commercialRights").toString())
        || (!terms.value("expiresAt").toString().isEmpty() && !utcTime(terms.value("expiresAt").toString()))
        || (terms.value("noExpiry").toBool() && !terms.value("expiresAt").toString().isEmpty()))
        return fail(error, QStringLiteral("声音授权名称、来源关系、商业权利或有效期无效。"));
    QSet<QString> purposes;
    for (const auto& value : terms.value("purposes").toList()) {
        const auto purpose = value.toString();
        if (value.metaType().id() != QMetaType::QString || !QStringList{"dialogue", "narration", "music", "effect", "lipsync"}.contains(purpose)
            || purposes.contains(purpose)) return fail(error, QStringLiteral("声音授权用途无效或重复。"));
        purposes.insert(purpose);
    }
    return true;
}
}
QVariantMap defaultVoiceAuthorizationTerms()
{
    return {{"name", QString{}}, {"owner", QString{}}, {"relationship", QString("unknown")}, {"source", QString{}},
        {"evidence", QString{}}, {"usageScope", QString{}}, {"purposes", QVariantList{}}, {"expiresAt", QString{}},
        {"noExpiry", false}, {"commercialRights", QString("unknown")}};
}
QString voiceAuthorizationDigest(const QVariantMap& terms)
{ return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject::fromVariantMap(terms)).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex()); }
QVariantMap voiceAuthorizationMap(const VoiceAuthorizationDraft& record)
{
    return {{"id", record.id}, {"terms", record.terms}, {"confirmedDigest", record.confirmedDigest}, {"confirmedAt", record.confirmedAt},
        {"revokedAt", record.revokedAt}, {"revocationReason", record.revocationReason}, {"assetLinks", record.assetLinks}};
}
bool decodeVoiceAuthorization(const QVariantMap& value, VoiceAuthorizationDraft* record, QString* error)
{
    if (value.size() != 7 || value.value("terms").metaType().id() != QMetaType::QVariantMap || value.value("assetLinks").metaType().id() != QMetaType::QVariantList)
        return fail(error, QStringLiteral("声音授权记录结构损坏。"));
    for (const auto& key : {"id", "confirmedDigest", "confirmedAt", "revokedAt", "revocationReason"})
        if (value.value(key).metaType().id() != QMetaType::QString) return fail(error, QStringLiteral("声音授权记录包含非文本字段。"));
    *record = {value.value("id").toString(), value.value("terms").toMap(), value.value("confirmedDigest").toString(),
        value.value("confirmedAt").toString(), value.value("revokedAt").toString(), value.value("revocationReason").toString(), value.value("assetLinks").toList()};
    return validTerms(record->terms, error);
}
bool validateVoiceAuthorizations(const ProjectDraft& draft, QString* error)
{
    if (draft.voiceAuthorizations.size() > 500) return fail(error, QStringLiteral("每部作品最多保存 500 条声音授权记录。"));
    QSet<QString> ids;
    for (const auto& record : draft.voiceAuthorizations) {
        if (QUuid::fromString(record.id).isNull() || ids.contains(record.id) || !validTerms(record.terms, error)) return fail(error, QStringLiteral("声音授权身份或内容无效。"));
        ids.insert(record.id);
        const auto digest = record.confirmedDigest;
        if (record.confirmedAt.isEmpty() != digest.isEmpty() || (!record.confirmedAt.isEmpty() && !utcTime(record.confirmedAt))
            || (!digest.isEmpty() && !validDigest(digest))
            || (!record.revokedAt.isEmpty() && (!utcTime(record.revokedAt) || record.revocationReason.trimmed().isEmpty()))
            || (record.revokedAt.isEmpty() && !record.revocationReason.isEmpty()) || record.revocationReason.size() > 4000 || record.assetLinks.size() > 5000)
            return fail(error, QStringLiteral("声音授权确认或撤销记录无效。"));
        QSet<QString> assets;
        for (const auto& value : record.assetLinks) {
            const auto link = value.toMap();
            if (value.metaType().id() != QMetaType::QVariantMap || link.size() != 3
                || link.value("assetId").metaType().id() != QMetaType::QString || link.value("scopeDigest").metaType().id() != QMetaType::QString
                || link.value("linkedAt").metaType().id() != QMetaType::QString || !utcTime(link.value("linkedAt").toString())
                || !validDigest(link.value("scopeDigest").toString()) || assets.contains(link.value("assetId").toString())
                || std::none_of(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& asset) { return asset.id == link.value("assetId") && asset.mediaType == "audio"; }))
                return fail(error, QStringLiteral("声音授权的关联资产记录无效。"));
            assets.insert(link.value("assetId").toString());
        }
    }
    return true;
}
QVariantMap evaluateVoiceAuthorization(const VoiceAuthorizationDraft& record, const QString& purpose, bool commercial, const QDateTime& now)
{
    const auto result = [](const QString& state, const QString& message, bool allowed = false) -> QVariantMap {
        return {{"status", state}, {"message", message}, {"allowed", allowed}};
    };
    QString error;
    if (!validTerms(record.terms, &error) || !now.isValid()) return result("invalid", QStringLiteral("授权记录或当前时间无效。"));
    if (!record.revokedAt.isEmpty()) return result("revoked", QStringLiteral("声音授权已撤销，禁止新生成；请复核关联资产。"));
    if (record.confirmedDigest.isEmpty() || record.confirmedDigest != voiceAuthorizationDigest(record.terms))
        return result("pending", QStringLiteral("授权尚未单独确认，或用途／期限已变更，禁止新生成。"));
    const auto confirmed = QDateTime::fromString(record.confirmedAt, Qt::ISODateWithMs);
    if (!confirmed.isValid() || confirmed > now) return result("pending", QStringLiteral("授权确认时间异常，请复核。"));
    const auto expiry = QDateTime::fromString(record.terms.value("expiresAt").toString(), Qt::ISODateWithMs);
    if (!record.terms.value("noExpiry").toBool() && (!expiry.isValid() || now >= expiry))
        return result("expired", QStringLiteral("声音授权已到期或有效期未知，禁止新生成。"));
    if (record.terms.value("relationship") == "unknown" || record.terms.value("owner").toString().trimmed().isEmpty()
        || record.terms.value("source").toString().trimmed().isEmpty() || record.terms.value("evidence").toString().trimmed().isEmpty()
        || record.terms.value("usageScope").toString().trimmed().isEmpty() || record.terms.value("purposes").toList().isEmpty())
        return result("pending", QStringLiteral("请补齐声音所有者、本人或授权关系、来源、依据和用途。"));
    if (!purpose.isEmpty() && !record.terms.value("purposes").toList().contains(purpose))
        return result("out_of_scope", QStringLiteral("当前用途不在已确认授权范围内，禁止新生成。"));
    if (commercial && record.terms.value("commercialRights") != "allowed")
        return result("commercial_unconfirmed", QStringLiteral("商业使用权未知或不允许，请重新确认；服务条款仍需另行核对。"));
    return result("confirmed", QStringLiteral("用户已确认此用途的声音授权；服务授权、服务条款与实际生成仍须另行核验。"), true);
}
QVariantList voiceAuthorizationAssets(const ProjectDraft& draft, const VoiceAuthorizationDraft& record)
{
    QVariantList result;
    const auto currentDigest = voiceAuthorizationDigest(record.terms);
    const bool invalid = !evaluateVoiceAuthorization(record, {}, false).value("allowed").toBool();
    for (const auto& value : record.assetLinks) {
        auto item = value.toMap(); const auto id = item.value("assetId").toString();
        const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& a) { return a.id == id; });
        item.insert("name", asset == draft.mediaAssets.cend() ? QStringLiteral("资产已缺失") : asset->sourceName);
        item.insert("needsReview", invalid || item.value("scopeDigest") != currentDigest);
        QVariantList locations;
        const auto episodeTitle = [&](const QString& episodeId) {
            const auto episode = std::find_if(draft.episodes.cbegin(), draft.episodes.cend(), [&](const auto& item) { return item.id == episodeId; });
            return episode == draft.episodes.cend() ? QStringLiteral("剧集已缺失") : episode->title;
        };
        for (const auto& line : draft.dialogueLines) for (const auto& clip : line.audioCandidates) if (clip.assetId == id)
            locations.append(QVariantMap{{"kind", "dialogue"}, {"episodeId", line.episodeId}, {"targetId", line.id}, {"label", clip.title}, {"episodeTitle", episodeTitle(line.episodeId)}});
        for (const auto& cue : draft.soundCues) for (const auto& clip : cue.candidates) if (clip.assetId == id)
            locations.append(QVariantMap{{"kind", "sound"}, {"episodeId", cue.episodeId}, {"targetId", cue.id}, {"label", cue.title}, {"episodeTitle", episodeTitle(cue.episodeId)}});
        for (const auto& value : locations) {
            const auto location = value.toMap();
            QString purpose;
            if (location.value("kind") == "dialogue") {
                const auto line = std::find_if(draft.dialogueLines.cbegin(), draft.dialogueLines.cend(), [&](const auto& l) { return l.id == location.value("targetId"); });
                purpose = line != draft.dialogueLines.cend() && line->speakerKind == "narration" ? QStringLiteral("narration") : QStringLiteral("dialogue");
            } else {
                const auto cue = std::find_if(draft.soundCues.cbegin(), draft.soundCues.cend(), [&](const auto& c) { return c.id == location.value("targetId"); });
                purpose = cue != draft.soundCues.cend() && cue->category == "music" ? QStringLiteral("music") : QStringLiteral("effect");
            }
            if (!evaluateVoiceAuthorization(record, purpose, false).value("allowed").toBool()) item.insert("needsReview", true);
        }
        item.insert("locations", locations); result.append(item);
    }
    return result;
}
QVariantList voiceAuthorizationWarnings(const ProjectDraft& draft, const QString& assetId, const QString& purpose)
{
    QVariantList findings;
    for (const auto& record : draft.voiceAuthorizations) {
        const auto link = std::find_if(record.assetLinks.cbegin(), record.assetLinks.cend(), [&](const auto& value) { return value.toMap().value("assetId") == assetId; });
        if (link == record.assetLinks.cend()) continue;
        auto assessment = evaluateVoiceAuthorization(record, purpose, false);
        if (assessment.value("allowed").toBool() && link->toMap().value("scopeDigest") != voiceAuthorizationDigest(record.terms))
            assessment = {{"status", "scope_changed"}, {"message", QStringLiteral("此资产仍关联旧授权范围，请复核后更新关联。")}, {"allowed", false}};
        if (!assessment.value("allowed").toBool()) {
            assessment.insert("authorizationId", record.id); assessment.insert("name", record.terms.value("name")); findings.append(assessment);
        }
    }
    return findings;
}
}
