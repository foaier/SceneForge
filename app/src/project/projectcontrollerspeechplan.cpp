#include "projectcontroller.h"
#include "../media/speechplan.h"
#include <QJsonObject>
#include <algorithm>

namespace sceneforge::project {
QVariantMap ProjectController::dialogueSpeechPlanSnapshot(const QString& lineId) const
{
    auto baseline = dialogueAudioSnapshot(lineId);
    if (baseline.isEmpty()) return {};
    const auto line = baseline.value("line").toMap();
    const auto plan = line.value("speechPlan").toMap();
    baseline.insert("plan", plan.isEmpty() ? media::defaultSpeechPlan(line.value("text").toString(), line.value("language").toString()) : plan);
    baseline.insert("planStale", !media::speechPlanMatches(plan, line.value("text").toString(), line.value("language").toString()));
    return baseline;
}
bool ProjectController::saveDialogueSpeechPlan(const QVariantMap& baseline, const QVariantMap& plan)
{
    if (!ensureNoPackageTask()) return false;
    const auto lineId = baseline.value("line").toMap().value("id").toString();
    const auto current = dialogueSpeechPlanSnapshot(lineId);
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("对白、角色要求或候选已变化，请重新打开朗读控制；尚未保存。")); return false;
    }
    const auto input = current.value("line").toMap();
    QString error;
    if (!media::validateSpeechPlan(plan, &error)) { setError(error); return false; }
    if (!media::speechPlanMatches(plan, input.value("text").toString(), input.value("language").toString())) {
        setError(QStringLiteral("朗读控制须与当前完整台词和语言一致，请重新核对片段与读法。")); return false;
    }
    auto candidate = m_draft;
    auto found = std::find_if(candidate.dialogueLines.begin(), candidate.dialogueLines.end(), [&](const auto& line) { return line.id == lineId; });
    found->speechPlan = plan;
    return commitAudioDraft(std::move(candidate), plan.isEmpty() ? QStringLiteral("已清除本句朗读控制，后续使用普通朗读；已有音频保留。")
        : QStringLiteral("本句朗读控制已保存，生成前可再次核对；已有配音只提示复核。"));
}
}
