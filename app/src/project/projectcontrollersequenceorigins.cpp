#include "projectcontroller.h"
#include "sequenceorigins.h"

namespace sceneforge::project {
QVariantMap ProjectController::editSequenceOrigins(const QVariantMap& baseline, const QString& contentId) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto versionId = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == versionId)
        return sequenceContentOrigins(draft, sequence, contentId);
    return {{"ready", false}, {"error", QStringLiteral("剪辑版本已不存在。")}};
}
QVariantMap ProjectController::resolveEditSequenceOrigin(const QVariantMap& baseline, const QString& contentId, const QString& key) const
{
    // 打开来源前再次从当前作品解析，不能接受界面提供的任意目标身份或旧窗口数据。
    const auto report = editSequenceOrigins(baseline, contentId);
    if (!report.value("ready").toBool()) return report;
    for (const auto& value : report.value("entries").toList()) {
        auto entry = value.toMap();
        if (entry.value("key").toString() != key) continue;
        if (!entry.value("available").toBool()) return {{"ready", false}, {"error", entry.value("warning")}};
        entry.insert("ready", true); entry.insert("projectId", currentProjectId()); entry.insert("root", currentProjectPath());
        return entry;
    }
    return {{"ready", false}, {"error", QStringLiteral("目标不是当前片段的已知来源，未执行跳转。")}};
}
} // 命名空间 sceneforge::project
