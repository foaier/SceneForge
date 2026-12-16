#include "projectcontroller.h"
#include "trustcatalog.h"
#include "../ai/aiserviceprofile.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSet>

namespace sceneforge::project {
namespace {
bool external(const AiGenerationTaskDraft& task)
{
    ai::AiServiceProfile profile; profile.endpoint = task.endpoint;
    return !profile.usesLoopbackEndpoint();
}
QVariantMap record(const AiGenerationTaskDraft& task)
{
    const auto manifest = QJsonDocument::fromJson(task.contextManifestJson.toUtf8()).object();
    const auto attempted = manifest.value("sendAttemptedAt").toString();
    const bool waiting = task.status == "awaiting_confirmation" || task.status == "queued";
    auto sources = manifest.value("sources").toArray().toVariantList();
    sources.append(manifest.value("sourceManifest").toArray().toVariantList());
    return {{"id", task.id}, {"service", task.serviceName}, {"endpoint", task.endpoint}, {"purpose", task.operation},
        {"targetTitle", task.targetTitle}, {"createdAt", task.createdAt}, {"attemptedAt", attempted},
        {"timeNotice", !attempted.isEmpty() ? QStringLiteral("本机尝试发送时间；不证明服务端接收或删除状态。")
            : waiting ? QStringLiteral("尚未发送。") : QStringLiteral("旧任务未保留单独的发送时间；任务创建时间仅作历史参考。")},
        {"status", task.status}, {"sources", sources}, {"referenceAssetIds", manifest.value("referenceAssetIds").toVariant()},
        {"systemInstruction", task.systemInstruction}, {"requestText", task.requestText},
        {"dataHandling", manifest.value("dataHandlingNote").toString(QStringLiteral("服务的数据处理、保留期限及删除渠道未知。"))},
        {"serviceDisclosure", manifest.value("serviceDisclosure").toObject().toVariantMap()},
        {"candidateCharacters", task.candidateText.size()}, {"snapshotDigest", trustDigest(QVariantMap{
            {"task", task.id}, {"status", task.status}, {"updatedAt", task.updatedAt}, {"manifest", task.contextManifestJson},
            {"request", task.requestText}, {"instruction", task.systemInstruction}, {"candidate", task.candidateText}, {"usage", task.usage}})}};
}
}
QVariantList ProjectController::externalSendRecords() const
{
    QVariantList result;
    for (const auto& task : m_draft.aiGenerationTasks) if (external(task)) result.append(record(task));
    return result;
}

QVariantMap ProjectController::previewSendRecordCleanup(const QStringList& taskIds) const
{
    if (!hasOpenProject() || taskIds.isEmpty() || taskIds.size() > 10000)
        return {{"ready", false}, {"error", QStringLiteral("请在当前作品选择要清理的本地发送记录。")}};
    QSet<QString> selected(taskIds.begin(), taskIds.end()); QHash<QString, const AiGenerationTaskDraft*> index;
    for (const auto& task : m_draft.aiGenerationTasks) index.insert(task.id, &task);
    for (const auto& taskId : selected)
        if (!index.contains(taskId) || !external(*index.value(taskId)))
            return {{"ready", false}, {"error", QStringLiteral("选择中包含已消失或非外部服务的记录，请重新核对。")}};
    // 视频父子记录共同描述一批任务，清理范围必须完整展示并保持关系闭合。
    bool expanded = true;
    while (expanded) {
        expanded = false;
        for (const auto& task : m_draft.aiGenerationTasks) {
            const auto video = QJsonDocument::fromJson(task.contextManifestJson.toUtf8()).object().value("videoTask").toObject();
            const auto parent = video.value("parentTaskId").toString();
            if (!parent.isEmpty() && (selected.contains(task.id) || selected.contains(parent))) {
                if (!selected.contains(task.id)) { selected.insert(task.id); expanded = true; }
                if (!selected.contains(parent)) { selected.insert(parent); expanded = true; }
            }
        }
    }
    QVariantList rows; QStringList ids;
    for (const auto& task : m_draft.aiGenerationTasks) if (selected.contains(task.id)) {
        if (task.status == "running" || task.status == "queued" || task.status == "awaiting_confirmation")
            return {{"ready", false}, {"error", QStringLiteral("所选记录或同批任务仍待发送或运行中，请先取消任务再清理。")}};
        rows.append(record(task)); ids.append(task.id);
    }
    if (rows.size() != selected.size()) return {{"ready", false}, {"error", QStringLiteral("发送记录关系不完整，未准备清理。")}};
    const QString notice = QStringLiteral("将清理列表内的本地生成任务记录，包括发送正文、指令、范围快照及记录中的未采用候选。"
        "正式作品与已保存媒体保持不变，其中另存的提示词或来源资料仍保留；已有备份和其他资料包也不受影响。"
        "本操作不保证磁盘级安全擦除，不会删除第三方服务已接收的数据；服务端删除渠道与限制请查看每条服务资料。");
    return {{"ready", true}, {"projectId", currentProjectId()}, {"projectName", currentProjectName()}, {"taskIds", ids},
        {"records", rows}, {"notice", notice}, {"digest", trustDigest(QVariantMap{{"projectId", currentProjectId()}, {"records", rows}})}};
}

bool ProjectController::clearSendRecords(const QVariantMap& baseline, bool explicitlyConfirmed)
{
    if (!ensureNoPackageTask()) return false;
    const auto current = previewSendRecordCleanup(baseline.value("taskIds").toStringList());
    if (!explicitlyConfirmed || !baseline.value("ready").toBool() || !current.value("ready").toBool()
        || baseline.value("projectId") != currentProjectId() || baseline.value("digest") != current.value("digest")) {
        setError(QStringLiteral("清理范围已变化或尚未明确确认；本地记录保持不变。")); return false;
    }
    const auto ids = current.value("taskIds").toStringList();
    auto candidate = m_draft;
    candidate.aiGenerationTasks.removeIf([&](const auto& task) { return ids.contains(task.id); });
    if (!commitAudioDraft(std::move(candidate), QStringLiteral("已清理所选本地任务记录；第三方服务副本、正式作品、已保存媒体和已有备份不受影响。"))) return false;
    clearError(); emit aiGenerationTasksChanged(); return true;
}
}
