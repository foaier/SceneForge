#include "sequencecompatibility.h"
#include "mediacompatibility.h"
#include <QCryptographicHash>
#include <QJsonDocument>

namespace sceneforge::media {
QVariantMap sequenceCompatibilityReview(const SequenceMediaSession& session, const SequencePreviewPlan& plan)
{
    if (!session.isPrepared()) return {{"allowed", false}, {"error", QStringLiteral("尚未完整核验预览来源。")}};
    const auto& inputs = *session.plan(); const auto& sequence = inputs.sequence;
    const project::SequenceFormat target{sequence.width, sequence.height, sequence.channels, sequence.frameRate};
    QVariantList rows; bool allowed = true, confirmation = false;
    for (const auto& source : session.decoded().sources) {
        auto report = describeMediaCompatibility(source.probe, target);
        QString name = QStringLiteral("来源素材");
        for (const auto& asset : inputs.assets) if (asset.id == source.assetId) { name = asset.sourceName; break; }
        report.insert("sourceName", name); report.insert("assetId", source.assetId);
        report.insert("streamIndex", source.probe.streamIndex);
        allowed = allowed && report.value("canProcess").toBool();
        confirmation = confirmation || report.value("requiresConfirmation").toBool(); rows.append(report);
    }
    QVariantMap review{{"sources", rows}, {"allowed", allowed}, {"requiresConfirmation", confirmation}, {"policyVersion", 1},
        {"contextDigest", QString::fromLatin1(inputs.contextDigest.toHex())}, {"firstFrame", plan.firstFrame}, {"endFrame", plan.endFrame},
        {"maximumDimension", plan.maximumDimension}};
    if (!plan.multicamGroupId.isEmpty()) review.insert("multicamGroupId", plan.multicamGroupId);
    const auto digest = QCryptographicHash::hash(QJsonDocument::fromVariant(review).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex();
    review.insert("digest", QString::fromLatin1(digest)); return review;
}
} // 命名空间 sceneforge::media
