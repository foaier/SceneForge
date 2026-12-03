#include "shotdesigncandidate.h"

#include "shotdesign.h"
#include "projectdraft.h"

#include <QJsonObject>
#include <QUuid>
#include <QDateTime>
#include <QSet>

namespace sceneforge::project {

bool validateShotDesignCandidates(const QList<ShotDesignCandidateDraft>& candidates, QString* error)
{
    if (candidates.size() > 50) {
        if (error) *error = QStringLiteral("一个镜头最多保留 50 个设计候选。");
        return false;
    }
    QSet<QString> identities;
    int acceptedCount = 0;
    for (const auto& candidate : candidates) {
        if (QUuid::fromString(candidate.id).isNull() || identities.contains(candidate.id)
            || candidate.title.trimmed().isEmpty() || candidate.title.size() > 120
            || candidate.description.size() > 65536
            || (candidate.status != QStringLiteral("candidate")
                && candidate.status != QStringLiteral("accepted")
                && candidate.status != QStringLiteral("rejected"))) {
            if (error) *error = QStringLiteral("镜头设计候选身份、标题、正文或状态无效。");
            return false;
        }
        if (candidate.status == QStringLiteral("accepted") && ++acceptedCount > 1) {
            if (error) *error = QStringLiteral("一个镜头只能有一个已采用的设计候选。");
            return false;
        }
        identities.insert(candidate.id);
        if (!validateShotDesign(candidate.design, error)) return false;
    }
    if (error) error->clear();
    return true;
}

QJsonArray shotDesignCandidatesToJson(const QList<ShotDesignCandidateDraft>& candidates)
{
    QJsonArray result;
    for (const auto& candidate : candidates) {
        result.append(QJsonObject{
            {QStringLiteral("id"), candidate.id},
            {QStringLiteral("title"), candidate.title},
            {QStringLiteral("description"), candidate.description},
            {QStringLiteral("design"), shotDesignToJson(candidate.design)},
            {QStringLiteral("status"), candidate.status},
            {QStringLiteral("createdAt"), candidate.createdAt}
        });
    }
    return result;
}

bool readShotDesignCandidates(const QJsonArray& value,
                              QList<ShotDesignCandidateDraft>* candidates,
                              QString* error)
{
    QList<ShotDesignCandidateDraft> result;
    for (const auto& entry : value) {
        if (!entry.isObject()) {
            if (error) *error = QStringLiteral("镜头设计候选记录格式无效。");
            return false;
        }
        const auto object = entry.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) {
            static const QSet<QString> keys{
                QStringLiteral("id"), QStringLiteral("title"), QStringLiteral("description"),
                QStringLiteral("design"), QStringLiteral("status"), QStringLiteral("createdAt")};
            if (!keys.contains(it.key())) {
                if (error) *error = QStringLiteral("镜头设计候选包含无法识别的字段。");
                return false;
            }
        }
        if (!object.value(QStringLiteral("id")).isString()
            || !object.value(QStringLiteral("title")).isString()
            || !object.value(QStringLiteral("description")).isString()
            || !object.value(QStringLiteral("design")).isObject()
            || !object.value(QStringLiteral("status")).isString()
            || !object.value(QStringLiteral("createdAt")).isString()) {
            if (error) *error = QStringLiteral("镜头设计候选字段格式无效。");
            return false;
        }
        ShotDesignCandidateDraft candidate;
        candidate.id = object.value(QStringLiteral("id")).toString();
        candidate.title = object.value(QStringLiteral("title")).toString();
        candidate.description = object.value(QStringLiteral("description")).toString();
        candidate.status = object.value(QStringLiteral("status")).toString();
        candidate.createdAt = object.value(QStringLiteral("createdAt")).toString();
        if (!readShotDesign(object.value(QStringLiteral("design")).toObject(),
                            &candidate.design, error)) return false;
        result.append(candidate);
    }
    if (!validateShotDesignCandidates(result, error)) return false;
    if (candidates) *candidates = result;
    return true;
}

void regenerateShotDesignCandidateIds(ShotDraft* shot)
{
    if (!shot) return;
    for (auto& candidate : shot->designCandidates) {
        candidate.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        candidate.status = QStringLiteral("candidate");
        candidate.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    }
}

} // 命名空间 sceneforge::project
