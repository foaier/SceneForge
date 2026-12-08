#include "projectcontroller.h"
#include "sequencelocks.h"
#include "editsequencecodec.h"
#include "sequenceinputs.h"
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QVariantMap view(const EditSequenceDraft& sequence)
{
    QByteArray bytes;
    return encodeEditSequence(sequence, &bytes, nullptr) ? QJsonDocument::fromJson(bytes).object().toVariantMap() : QVariantMap{};
}
bool same(const QVariantMap& a, const QVariantMap& b)
{ return !a.isEmpty() && QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
}
QVariantList ProjectController::editSequences() const
{
    QVariantList result;
    for (const auto& sequence : m_draft.editSequences) if (sequence.episodeId == currentEpisodeId()) {
        auto item = view(sequence); SequenceInputPlan plan; QString error; QVariantList issues;
        if (collectSequenceInputs(m_draft, sequence.versionId, &plan, &error))
            for (const auto& issue : plan.issues) issues.append(QVariantMap{{"clipId", issue.clipId}, {"message", issue.message}, {"code", issue.code}});
        item.insert("issues", issues); item.insert("sourceError", error); result.append(item);
    }
    return result;
}
QVariantMap ProjectController::editSequenceSnapshot(const QString& versionId) const
{
    if (!hasOpenProject() || !selectedEpisode()) return {};
    QVariantMap sequence;
    if (!versionId.isEmpty()) {
        const auto found = std::find_if(m_draft.editSequences.cbegin(), m_draft.editSequences.cend(), [&](const auto& s) {
            return s.versionId == versionId && s.episodeId == currentEpisodeId();
        });
        if (found == m_draft.editSequences.cend()) return {};
        sequence = view(*found); if (sequence.isEmpty()) return {};
    }
    // 使用会话内递增修订，关闭重开、改回原值也不能让旧编辑窗口重新有效。
    return {{"projectId", currentProjectId()}, {"root", currentProjectPath()}, {"episodeId", currentEpisodeId()},
        {"contextRevision", QString::number(m_structureRevision)}, {"sequence", sequence}};
}
bool ProjectController::captureEditSequence(const QVariantMap& baseline, ProjectInfo* project, ProjectDraft* draft, QString* error) const
{
    if (error) error->clear();
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    if (!project || !draft || !same(baseline, editSequenceSnapshot(version))) {
        if (error) *error = QStringLiteral("作品、分集或剪辑版本已变化，请重新打开后操作；旧草稿没有写入。");
        return false;
    }
    *project = m_repository.currentProject(); *draft = m_draft; return true;
}
QString ProjectController::createEditSequence(const QVariantMap& baseline, const QString& name, const QString& language,
    int rateNumerator, int rateDenominator, int width, int height)
{
    if (!ensureNoPackageTask()) return {};
    if (!same(baseline, editSequenceSnapshot())) { setError(QStringLiteral("新建剪辑的作品上下文已变化，请重新开始。")); return {}; }
    EditSequenceDraft sequence;
    sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id(); sequence.episodeId = currentEpisodeId();
    sequence.name = name.trimmed(); sequence.language = language.trimmed(); sequence.frameRate = {rateNumerator, rateDenominator};
    sequence.width = width; sequence.height = height;
    sequence.videoTracks = {{id(), QStringLiteral("画面 1"), true, {}}};
    sequence.audioTracks = {{id(), QStringLiteral("声音 1"), false, {}}};
    QString error;
    if (!validateEditSequence(sequence, &error)) { setError(error); return {}; }
    auto draft = m_draft; draft.editSequences.append(sequence);
    if (!commitAudioDraft(std::move(draft), QStringLiteral("已创建空剪辑版本，请从作品素材中添加片段。"))) return {};
    return sequence.versionId;
}
QString ProjectController::copyEditSequence(const QVariantMap& baseline, const QString& name)
{
    if (!ensureNoPackageTask()) return {};
    ProjectInfo project; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &project, &draft, &error)) { setError(error); return {}; }
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (const auto& source : m_draft.editSequences) if (source.versionId == version) {
        EditSequenceDraft copied;
        if (!forkEditSequenceVersion(source, name.trimmed(), &copied, &error)) { setError(error); return {}; }
        draft.editSequences.append(copied);
        if (!commitAudioDraft(std::move(draft), QStringLiteral("已创建独立剪辑版本，原版本保持不变。"))) return {};
        return copied.versionId;
    }
    setError(QStringLiteral("请先选择一个剪辑版本。")); return {};
}
bool ProjectController::commitEditSequence(const QVariantMap& baseline, EditSequenceDraft candidate, const QString& message, bool restoreLocks)
{
    if (!ensureNoPackageTask()) return false;
    ProjectInfo project; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &project, &draft, &error)) { setError(error); return false; }
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    auto found = std::find_if(draft.editSequences.begin(), draft.editSequences.end(), [&](const auto& s) { return s.versionId == version; });
    if (found == draft.editSequences.end() || candidate.sequenceId != found->sequenceId || candidate.versionId != found->versionId
        || candidate.episodeId != found->episodeId || candidate.parentVersionId != found->parentVersionId || candidate.revisionId != found->revisionId) {
        setError(QStringLiteral("剪辑版本身份、归属或旧修订不符，未写入。")); return false;
    }
    if (candidate == *found) return true;
    auto protectedCandidate = candidate;
    // 已确认的历史恢复可带回历史锁；当前有锁时仍须先解除，不隐式绕过保护。
    if (restoreLocks && found->lockedIds.isEmpty()) protectedCandidate.lockedIds.clear();
    if (!validateSequenceLockedEdit(*found, protectedCandidate, &error)) { setError(error); return false; }
    candidate.revisionId = id();
    if (!validateEditSequence(candidate, &error)) { setError(error); return false; }
    *found = std::move(candidate);
    return commitAudioDraft(std::move(draft), message);
}
bool ProjectController::appendEditSequenceClip(const QVariantMap& baseline, const QString& trackId, const SequenceVideoClip& clip)
{
    ProjectInfo project; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &project, &draft, &error)) { setError(error); return false; }
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (auto& sequence : draft.editSequences) if (sequence.versionId == version)
        for (auto& track : sequence.videoTracks) if (track.id == trackId) {
            track.clips.append(clip); SequenceInputPlan plan;
            if (!collectSequenceInputs(draft, version, &plan, &error)) { setError(error); return false; }
            return commitEditSequence(baseline, sequence, QStringLiteral("已添加经过实际探测的视频片段，原素材保持不变。"));
        }
    setError(QStringLiteral("目标视频轨已不存在。")); return false;
}
bool ProjectController::appendEditSequenceClip(const QVariantMap& baseline, const QString& trackId, const SequenceAudioClip& clip)
{
    ProjectInfo project; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &project, &draft, &error)) { setError(error); return false; }
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    for (auto& sequence : draft.editSequences) if (sequence.versionId == version)
        for (auto& track : sequence.audioTracks) if (track.id == trackId) {
            track.clips.append(clip); SequenceInputPlan plan;
            if (!collectSequenceInputs(draft, version, &plan, &error)) { setError(error); return false; }
            return commitEditSequence(baseline, sequence, QStringLiteral("已添加经过实际探测的声音片段，原录音与候选保持不变。"));
        }
    setError(QStringLiteral("目标声音轨已不存在。")); return false;
}
} // 命名空间 sceneforge::project
