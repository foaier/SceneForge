#include "qualityfinding.h"

#include <QCryptographicHash>

namespace sceneforge::project {
namespace {
QString findingId(const QString& code, const QString& scopeId, const QString& fingerprint)
{
    const QByteArray source = (code + QLatin1Char('|') + scopeId + QLatin1Char('|')
                               + fingerprint).toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha256)
                                   .toHex());
}

} // 匿名命名空间

QVariantMap qualityFinding(const QString& code,
                    const QString& scopeId,
                    const QString& location,
                    const QString& title,
                    const QString& reason,
                    const QString& suggestion,
                    const QString& fingerprint,
                    const QVariantMap& reviewedStatuses)
{
    const QString id = findingId(code, scopeId, fingerprint);
    const auto saved = reviewedStatuses.value(id);
    const auto review = saved.toMap();
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("code"), code},
        {QStringLiteral("scopeId"), scopeId},
        {QStringLiteral("location"), location},
        {QStringLiteral("title"), title},
        {QStringLiteral("reason"), reason},
        {QStringLiteral("suggestion"), suggestion},
        {QStringLiteral("status"), review.isEmpty() ? saved.toString() : review.value(QStringLiteral("status")).toString()},
        {QStringLiteral("reviewReason"), review.value(QStringLiteral("reviewReason")).toString()}
    };
}

} // 命名空间 sceneforge::project
