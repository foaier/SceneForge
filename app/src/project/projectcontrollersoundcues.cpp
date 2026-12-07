#include "projectcontroller.h"
#include "shotmediaasset.h"
#include "soundmixplan.h"
#include <QDateTime>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool same(const QVariantMap& left, const QVariantMap& right)
{ return !left.isEmpty() && QJsonObject::fromVariantMap(left) == QJsonObject::fromVariantMap(right); }
}
QVariantMap ProjectController::soundMixSnapshot(const QString& language, const QString& sceneId, const QString& shotId) const
{
    auto result = soundMixPlan(m_draft, currentEpisodeId(), language, sceneId, shotId);
    if (result.isEmpty()) return result;
    result.insert("projectId", currentProjectId());
    auto issues = result.value("issues").toList();
    for (const auto& value : result.value("sources").toList()) {
        const auto source = value.toMap(); const auto id = source.value("asset").toMap().value("id").toString();
        const auto asset = std::find_if(m_draft.mediaAssets.cbegin(), m_draft.mediaAssets.cend(), [&](const auto& item) { return item.id == id; });
        if (asset == m_draft.mediaAssets.cend() || shotMediaAssetFile(currentProjectPath(), *asset).isEmpty()) {
            issues.append(QVariantMap{{"level", "error"}, {"title", source.value("title")}, {"detail", QStringLiteral("声音原件缺失或大小变化，请重新导入。")}});
            result.insert("ready", false);
        }
    }
    result.insert("issues", issues); return result;
}
QVariantList ProjectController::soundCues() const
{
    QVariantList result;
    for (const auto& cue : m_draft.soundCues) if (cue.episodeId == currentEpisodeId()) result.append(soundCueView(m_draft, cue));
    return result;
}
QVariantMap ProjectController::soundCueSnapshot(const QString& cueId) const
{
    if (!hasOpenProject() || !selectedEpisode()) return {};
    SoundCueDraft empty; empty.episodeId = currentEpisodeId();
    const auto* cue = cueId.isEmpty() ? &empty : findSoundCue(m_draft, cueId);
    if (!cue || cue->episodeId != currentEpisodeId()) return {};
    QVariantList candidates;
    for (const auto& clip : cue->candidates) {
        auto view = soundCandidateMap(clip);
        const auto asset = std::find_if(m_draft.mediaAssets.cbegin(), m_draft.mediaAssets.cend(), [&](const auto& item) { return item.id == clip.assetId; });
        if (asset == m_draft.mediaAssets.cend()) continue;
        view.insert("asset", QVariantMap{{"id", asset->id}, {"relativePath", asset->relativePath}, {"sha256", asset->sha256},
            {"fileSize", asset->fileSize}, {"sourceName", asset->sourceName}, {"format", asset->format}});
        view.insert("fileMissing", shotMediaAssetFile(currentProjectPath(), *asset).isEmpty());
        view.insert("stale", !same(clip.directionSnapshot, soundDirectionSnapshot(*cue)));
        view.insert("clipStartSeconds", double(clip.firstFrame) / clip.format.sampleRate);
        view.insert("clipEndSeconds", double(clip.endFrame) / clip.format.sampleRate);
        candidates.append(view);
    }
    return {{"projectId", currentProjectId()}, {"episodeId", currentEpisodeId()}, {"cue", soundCueView(m_draft, *cue)},
        {"candidates", candidates}};
}
bool ProjectController::saveSoundCue(const QVariantMap& baseline, const QVariantMap& edits)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("cue").toMap().value("id").toString();
    if (!same(soundCueSnapshot(id), baseline)) { setError(QStringLiteral("作品或声音条目已变化，请刷新后修改。")); return false; }
    SoundCueDraft cue;
    if (!id.isEmpty()) cue = *findSoundCue(m_draft, id);
    else { cue.id = QUuid::createUuid().toString(QUuid::WithoutBraces); cue.episodeId = currentEpisodeId(); }
    auto raw = soundCueMap(cue);
    for (auto it = edits.cbegin(); it != edits.cend(); ++it) {
        if (!QStringList{"title", "category", "language", "sceneId", "shotId", "directions", "startMilliseconds", "gain", "muted", "duckForDialogue"}.contains(it.key())) {
            setError(QStringLiteral("声音条目包含未知修改字段。")); return false;
        }
        raw.insert(it.key(), it.value());
    }
    QString error;
    if (!decodeSoundCue(raw, &cue, &error)) { setError(error); return false; }
    cue.title = cue.title.trimmed(); cue.language = cue.language.trimmed();
    const auto previous = baseline.value("cue").toMap();
    const bool changedTarget = cue.sceneId != previous.value("sceneId").toString() || cue.shotId != previous.value("shotId").toString();
    const bool targetMissing = soundCueView(m_draft, cue).value("targetMissing").toBool();
    if (changedTarget && targetMissing) { setError(QStringLiteral("请选择本集仍存在的场次和所属镜头。")); return false; }
    if ((changedTarget || edits.contains("startMilliseconds")) && !targetMissing) cue.positionUnresolved = false;
    auto candidate = m_draft;
    if (id.isEmpty()) candidate.soundCues.append(cue);
    else for (auto& item : candidate.soundCues) if (item.id == id) item = cue;
    return commitAudioDraft(std::move(candidate), QStringLiteral("声音条目已保存。"));
}
bool ProjectController::removeSoundCue(const QVariantMap& baseline)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("cue").toMap().value("id").toString();
    if (id.isEmpty() || !same(soundCueSnapshot(id), baseline)) { setError(QStringLiteral("声音条目已变化，请刷新后再移除。")); return false; }
    auto candidate = m_draft;
    candidate.soundCues.removeIf([&](const auto& cue) { return cue.id == id; });
    return commitAudioDraft(std::move(candidate), QStringLiteral("声音条目已移除，素材原件仍保留。"));
}
bool ProjectController::appendSoundRecording(const QVariantMap& baseline, const MediaAssetDraft& asset,
    const media::WaveAudioInfo& format, const QString& title, const QString& source, const QString& rights, const QString& evidence)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("cue").toMap().value("id").toString();
    if (id.isEmpty() || !same(soundCueSnapshot(id), baseline)) { setError(QStringLiteral("声音条目已变化，导入结果未写入，请刷新后重试。")); return false; }
    auto candidate = m_draft;
    auto cue = std::find_if(candidate.soundCues.begin(), candidate.soundCues.end(), [&](const auto& item) { return item.id == id; });
    SoundCandidateDraft clip;
    clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces); clip.assetId = asset.id;
    clip.title = title.trimmed(); clip.sourceDescription = source.trimmed(); clip.rightsStatus = rights; clip.rightsEvidence = evidence.trimmed();
    clip.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); clip.format = format; clip.endFrame = format.frameCount;
    clip.directionSnapshot = soundDirectionSnapshot(*cue); cue->candidates.append(clip); candidate.mediaAssets.append(asset);
    return commitAudioDraft(std::move(candidate), QStringLiteral("声音候选已保存，请试听后选择是否采用。"));
}
bool ProjectController::editSoundCandidate(const QVariantMap& baseline, const QString& candidateId, const QVariantMap& edits)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("cue").toMap().value("id").toString();
    if (id.isEmpty() || !same(soundCueSnapshot(id), baseline)) { setError(QStringLiteral("声音条目或候选已变化，请刷新后再修改。")); return false; }
    auto candidate = m_draft;
    auto cue = std::find_if(candidate.soundCues.begin(), candidate.soundCues.end(), [&](const auto& item) { return item.id == id; });
    auto clip = std::find_if(cue->candidates.begin(), cue->candidates.end(), [&](const auto& item) { return item.id == candidateId; });
    if (clip == cue->candidates.end()) { setError(QStringLiteral("声音候选不存在。")); return false; }
    auto raw = audioClipMap(*clip);
    for (auto it = edits.cbegin(); it != edits.cend(); ++it) {
        if (!QStringList{"title", "sourceDescription", "rightsStatus", "rightsEvidence", "status", "firstFrame", "endFrame"}.contains(it.key())) {
            setError(QStringLiteral("声音候选包含未知修改字段。")); return false;
        }
        raw.insert(it.key(), it.value());
    }
    QString error;
    if (!decodeAudioClip(raw, &*clip, &error)) { setError(error); return false; }
    if (clip->status == "accepted") {
        const auto asset = std::find_if(candidate.mediaAssets.cbegin(), candidate.mediaAssets.cend(), [&](const auto& item) { return item.id == clip->assetId; });
        if (asset == candidate.mediaAssets.cend() || shotMediaAssetFile(currentProjectPath(), *asset).isEmpty()) {
            setError(QStringLiteral("声音原件缺失，无法采用；候选记录仍保留。")); return false;
        }
        for (auto& other : cue->candidates) if (other.id != clip->id && other.status == "accepted") other.status = QStringLiteral("candidate");
    }
    return commitAudioDraft(std::move(candidate), QStringLiteral("声音候选已更新。"));
}
bool ProjectController::removeSoundCandidate(const QVariantMap& baseline, const QString& candidateId)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("cue").toMap().value("id").toString();
    if (id.isEmpty() || !same(soundCueSnapshot(id), baseline)) { setError(QStringLiteral("声音候选已变化，请刷新后再移除。")); return false; }
    auto candidate = m_draft;
    auto cue = std::find_if(candidate.soundCues.begin(), candidate.soundCues.end(), [&](const auto& item) { return item.id == id; });
    if (!cue->candidates.removeIf([&](const auto& item) { return item.id == candidateId; })) { setError(QStringLiteral("声音候选不存在。")); return false; }
    return commitAudioDraft(std::move(candidate), QStringLiteral("候选关系已移除，素材原件仍保留。"));
}
} // 命名空间 sceneforge::project
