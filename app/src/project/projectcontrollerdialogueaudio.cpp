#include "projectcontroller.h"
#include "shotmediaasset.h"
#include "dialogueaudioreview.h"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
bool ProjectController::audioIoBusy() const { return m_audioIoBusy; }
QVariantMap ProjectController::dialogueAudioReview(const QString& language) const
{
    QSet<QString> missing;
    for (const auto& asset : m_draft.mediaAssets)
        if (QStringList{"audio", "video", "subtitle"}.contains(asset.mediaType)
            && shotMediaAssetFile(currentProjectPath(), asset).isEmpty()) missing.insert(asset.id);
    return reviewDialogueAudio(m_draft, currentEpisodeId(), language, missing);
}
bool ProjectController::beginAudioIo()
{
    if (!hasOpenProject() || !ensureNoPackageTask()) return false;
    m_audioIoBusy = true;
    emit audioIoChanged();
    return true;
}
void ProjectController::endAudioIo()
{
    if (!m_audioIoBusy) return;
    m_audioIoBusy = false;
    emit audioIoChanged();
}
QVariantMap ProjectController::dialogueAudioSnapshot(const QString& lineId) const
{
    auto result = dialogueLineSnapshot(lineId);
    if (result.isEmpty()) return {};
    const auto* line = findDialogueLine(m_draft, lineId);
    QVariantList candidates;
    for (const auto& audio : line->audioCandidates) {
        auto value = dialogueAudioView(m_draft, *line, audio);
        const auto asset = std::find_if(m_draft.mediaAssets.cbegin(), m_draft.mediaAssets.cend(), [&](const auto& item) { return item.id == audio.assetId; });
        if (asset == m_draft.mediaAssets.cend()) continue;
        value.insert("asset", QVariantMap{{"id", asset->id}, {"relativePath", asset->relativePath},
            {"sha256", asset->sha256}, {"fileSize", asset->fileSize}, {"sourceName", asset->sourceName}, {"format", asset->format}});
        value.insert("fileMissing", shotMediaAssetFile(currentProjectPath(), *asset).isEmpty());
        candidates.append(value);
    }
    result.insert("candidates", candidates);
    result.insert("input", dialogueAudioInput(m_draft, *line));
    return result;
}
bool ProjectController::commitAudioDraft(ProjectDraft&& candidate, const QString& message, const SequenceHistoryMove* historyMove)
{
    QString error;
    if (!m_repository.saveDraft(candidate, &error, {}, {}, historyMove)) { setError(error); return false; }
    m_draft = std::move(candidate);
    ++m_structureRevision;
    markSaved();
    emit draftChanged();
    refreshHistory();
    refreshStoryImpacts();
    setOperationMessage(message);
    return true;
}
bool ProjectController::appendDialogueRecording(const QVariantMap& baseline, const MediaAssetDraft& asset,
    const media::WaveAudioInfo& format, const QString& title, const QString& sourceDescription,
    const QString& rightsStatus, const QString& rightsEvidence, const QVariantMap& generation)
{
    if (!ensureNoPackageTask()) return false;
    const auto lineId = baseline.value("line").toMap().value("id").toString();
    const auto current = dialogueAudioSnapshot(lineId);
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("对白、声音设定或候选已变化，导入结果未写入；请重新核对后导入。"));
        return false;
    }
    auto candidate = m_draft;
    auto line = std::find_if(candidate.dialogueLines.begin(), candidate.dialogueLines.end(), [&](const auto& item) { return item.id == lineId; });
    if (line->audioCandidates.size() >= 50) { setError(QStringLiteral("该句已有 50 个音频候选，请先整理。")); return false; }
    DialogueAudioDraft audio;
    audio.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    audio.assetId = asset.id;
    audio.title = title.trimmed();
    audio.sourceDescription = sourceDescription.trimmed();
    audio.rightsStatus = rightsStatus;
    audio.rightsEvidence = rightsEvidence.trimmed();
    audio.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    audio.inputSnapshot = dialogueAudioInput(candidate, *line);
    audio.format = format;
    audio.endFrame = format.frameCount;
    audio.generation = generation;
    candidate.mediaAssets.append(asset);
    line->audioCandidates.append(audio);
    return commitAudioDraft(std::move(candidate), QStringLiteral("录音已作为新候选保存，请试听后选择是否采用。"));
}
bool ProjectController::editDialogueAudio(const QVariantMap& baseline, const QString& candidateId, const QVariantMap& edits)
{
    if (!ensureNoPackageTask()) return false;
    const auto lineId = baseline.value("line").toMap().value("id").toString();
    const auto current = dialogueAudioSnapshot(lineId);
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("对白或音频候选已变化，请刷新后再修改。"));
        return false;
    }
    auto candidate = m_draft;
    auto line = std::find_if(candidate.dialogueLines.begin(), candidate.dialogueLines.end(), [&](const auto& item) { return item.id == lineId; });
    auto audio = std::find_if(line->audioCandidates.begin(), line->audioCandidates.end(), [&](const auto& item) { return item.id == candidateId; });
    if (audio == line->audioCandidates.end()) { setError(QStringLiteral("该音频候选不存在。")); return false; }
    for (auto it = edits.cbegin(); it != edits.cend(); ++it) {
        if (QStringList{"title", "sourceDescription", "rightsStatus", "rightsEvidence", "status", "shotId"}.contains(it.key())) {
            if (it.value().metaType().id() != QMetaType::QString) { setError(QStringLiteral("音频候选字段必须为文本。")); return false; }
            const auto text = it.value().toString();
            if (it.key() == "title") audio->title = text.trimmed();
            else if (it.key() == "sourceDescription") audio->sourceDescription = text.trimmed();
            else if (it.key() == "rightsStatus") audio->rightsStatus = text;
            else if (it.key() == "rightsEvidence") audio->rightsEvidence = text;
            else if (it.key() == "status") audio->status = text;
            else {
                if (!text.isEmpty() && std::none_of(selectedEpisode()->shots.cbegin(), selectedEpisode()->shots.cend(), [&](const auto& shot) { return shot.id == text; })) {
                    setError(QStringLiteral("请选择本集仍存在的镜头。")); return false;
                }
                audio->shotId = text;
            }
        } else if (QStringList{"clipStartSeconds", "clipEndSeconds", "placementSeconds"}.contains(it.key())) {
            const auto type = it.value().metaType().id();
            const auto number = it.value().toDouble();
            if ((type != QMetaType::Double && type != QMetaType::Int && type != QMetaType::LongLong)
                || !std::isfinite(number) || number < 0 || number > 86400) {
                setError(QStringLiteral("音频时间须为 0–86400 秒的有效数字。")); return false;
            }
            if (it.key() == "placementSeconds") audio->placementMilliseconds = qRound64(number * 1000);
            else if (it.key() == "clipStartSeconds") audio->firstFrame = qRound64(number * audio->format.sampleRate);
            else audio->endFrame = qRound64(number * audio->format.sampleRate);
        } else if (it.key() == "mixSettings") {
            QString error;
            if (!decodeDialogueMixSettings(it.value(), &audio->mixSettings, &error)) { setError(error); return false; }
        } else { setError(QStringLiteral("音频候选包含未知修改字段。")); return false; }
    }
    if (edits.contains("placementSeconds") || edits.contains("shotId")) {
        const bool validTarget = audio->shotId.isEmpty() || std::any_of(selectedEpisode()->shots.cbegin(), selectedEpisode()->shots.cend(),
            [&](const auto& shot) { return shot.id == audio->shotId; });
        if (validTarget) audio->positionUnresolved = false;
    }
    if (audio->status == "accepted") {
        if (audio->rightsStatus == "unusable") {
            setError(QStringLiteral("不可使用的录音不能作为采用版本，请先拒绝此候选或恢复为备选。")); return false;
        }
        if (current.value("candidates").toList().isEmpty()) return false;
        const auto asset = std::find_if(candidate.mediaAssets.cbegin(), candidate.mediaAssets.cend(), [&](const auto& item) { return item.id == audio->assetId; });
        if (asset == candidate.mediaAssets.cend() || shotMediaAssetFile(currentProjectPath(), *asset).isEmpty()) {
            setError(QStringLiteral("音频原件缺失，无法设为采用版本；候选记录仍保留。")); return false;
        }
        for (auto& other : line->audioCandidates) if (other.id != candidateId && other.status == "accepted") other.status = QStringLiteral("candidate");
    }
    return commitAudioDraft(std::move(candidate), QStringLiteral("音频候选已更新，其他对白及录音原件保持不变。"));
}
bool ProjectController::removeDialogueAudio(const QVariantMap& baseline, const QString& candidateId)
{
    if (!ensureNoPackageTask()) return false;
    const auto lineId = baseline.value("line").toMap().value("id").toString();
    const auto current = dialogueAudioSnapshot(lineId);
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("对白或音频候选已变化，请刷新后再移除。")); return false;
    }
    auto candidate = m_draft;
    auto line = std::find_if(candidate.dialogueLines.begin(), candidate.dialogueLines.end(), [&](const auto& item) { return item.id == lineId; });
    if (!line->audioCandidates.removeIf([&](const auto& audio) { return audio.id == candidateId; })) {
        setError(QStringLiteral("该音频候选不存在。")); return false;
    }
    // 只移除当前句的候选关系，作品媒体原件可能仍被历史或其他对白使用。
    return commitAudioDraft(std::move(candidate), QStringLiteral("候选已移除，录音原件仍保留在作品中。"));
}
} // 命名空间 sceneforge::project
