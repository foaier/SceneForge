#include "projectcontroller.h"
#include "dialoguemedialink.h"
#include <QJsonObject>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
bool same(const QVariantMap& a, const QVariantMap& b)
{ return QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
}
QVariantList ProjectController::subtitleTracks() const
{
    QVariantList tracks;
    for (const auto& track : m_draft.subtitleTracks) if (track.episodeId == currentEpisodeId()) tracks.append(subtitleTrackView(m_draft, track));
    return tracks;
}
QVariantMap ProjectController::subtitleTrackSnapshot(const QString& trackId) const
{
    for (const auto& track : m_draft.subtitleTracks) if (track.id == trackId && track.episodeId == currentEpisodeId())
        return {{"projectId", currentProjectId()}, {"episodeId", currentEpisodeId()}, {"track", subtitleTrackView(m_draft, track)}};
    return {};
}
bool ProjectController::createSubtitleFromDialogue(const QVariantMap& baseline)
{
    if (!ensureNoPackageTask()) return false;
    const auto lineId = baseline.value("line").toMap().value("id").toString();
    const auto current = dialogueAudioSnapshot(lineId);
    if (current.isEmpty() || !same(current, baseline)) { setError(QStringLiteral("对白或录音已变化，请重新选择后创建字幕。")); return false; }
    const auto* line = findDialogueLine(m_draft, lineId);
    const auto audio = std::find_if(line->audioCandidates.cbegin(), line->audioCandidates.cend(), [](const auto& a) { return a.status == "accepted"; });
    if (audio == line->audioCandidates.cend() || audio->positionUnresolved) {
        setError(QStringLiteral("请先采用一条录音并确认其时间位置，再从该句创建字幕。")); return false;
    }
    const auto audioView = dialogueAudioView(m_draft, *line, *audio);
    if (audioView.value("shotMissing").toBool()) { setError(QStringLiteral("原镜头已不存在，请先重新定位录音。")); return false; }
    for (const auto& track : m_draft.subtitleTracks) if (track.episodeId == currentEpisodeId()
        && track.language == line->language && track.shotId == audio->shotId && !track.positionUnresolved)
        for (const auto& segment : track.segments) if (segment.dialogueId == lineId && segment.candidateId == audio->id) {
            setError(QStringLiteral("这条录音已有字幕，请在字幕对照中编辑；不会覆盖已有字幕。")); return false;
        }
    auto candidate = m_draft;
    auto track = std::find_if(candidate.subtitleTracks.begin(), candidate.subtitleTracks.end(), [&](const auto& t) {
        return t.episodeId == currentEpisodeId() && t.language == line->language && t.shotId == audio->shotId && !t.positionUnresolved;
    });
    if (track == candidate.subtitleTracks.end()) {
        SubtitleTrackDraft value;
        value.id = newId(); value.episodeId = currentEpisodeId(); value.language = line->language; value.shotId = audio->shotId;
        candidate.subtitleTracks.append(value); track = std::prev(candidate.subtitleTracks.end());
    }
    SubtitleSegmentDraft segment;
    segment.id = newId(); segment.revisionId = newId(); segment.dialogueId = lineId; segment.candidateId = audio->id;
    segment.text = line->text; segment.startMilliseconds = audio->placementMilliseconds;
    segment.endMilliseconds = segment.startMilliseconds + ((audio->endFrame - audio->firstFrame) * 1000 + audio->format.sampleRate - 1) / audio->format.sampleRate;
    segment.sourceSnapshot = dialogueMediaLinkInput(m_draft, *line, *audio);
    track->segments.append(segment); track->revisionId = newId();
    std::stable_sort(track->segments.begin(), track->segments.end(), [](const auto& a, const auto& b) { return a.startMilliseconds < b.startMilliseconds; });
    return commitAudioDraft(std::move(candidate), QStringLiteral("已从采用录音的台词和时间创建字幕草案，请逐句复核。"));
}
bool ProjectController::saveSubtitleSegment(const QVariantMap& baseline, const QString& segmentId, const QVariantMap& values, bool confirm)
{
    if (!ensureNoPackageTask()) return false;
    const auto trackId = baseline.value("track").toMap().value("id").toString();
    const auto current = subtitleTrackSnapshot(trackId);
    if (current.isEmpty() || !same(current, baseline)) { setError(QStringLiteral("字幕、对白或录音已变化，请重新打开对照；未保存文字仍留在窗口中。")); return false; }
    qint64 start = 0, end = 0;
    if (values.size() != 3 || values.value("text").metaType().id() != QMetaType::QString
        || !readAudioInteger(values.value("startMilliseconds"), &start) || !readAudioInteger(values.value("endMilliseconds"), &end)) {
        setError(QStringLiteral("请填写字幕正文及整数毫秒起止时间。")); return false;
    }
    auto candidate = m_draft;
    auto track = std::find_if(candidate.subtitleTracks.begin(), candidate.subtitleTracks.end(), [&](const auto& t) { return t.id == trackId; });
    auto segment = std::find_if(track->segments.begin(), track->segments.end(), [&](const auto& s) { return s.id == segmentId; });
    if (segment == track->segments.end()) { setError(QStringLiteral("字幕段已不存在。")); return false; }
    if (segment->text != values.value("text").toString() || segment->startMilliseconds != start || segment->endMilliseconds != end) {
        segment->text = values.value("text").toString(); segment->startMilliseconds = start; segment->endMilliseconds = end;
        segment->revisionId = newId();
    }
    if (confirm) {
        const auto source = currentSubtitleSource(candidate, *track, *segment);
        if (source.isEmpty() || track->positionUnresolved) { setError(QStringLiteral("原对白、录音或时间零点无法确认，请先恢复来源或创建新字幕草案。")); return false; }
        segment->sourceSnapshot = source; segment->confirmedRevisionId = segment->revisionId;
    }
    track->revisionId = newId();
    std::stable_sort(track->segments.begin(), track->segments.end(), [](const auto& a, const auto& b) { return a.startMilliseconds < b.startMilliseconds; });
    return commitAudioDraft(std::move(candidate), QStringLiteral("字幕修订已保存，录音和原台词保持独立；差异提示仍可查看。"));
}
bool ProjectController::removeSubtitleSegment(const QVariantMap& baseline, const QString& segmentId)
{
    if (!ensureNoPackageTask()) return false;
    const auto trackId = baseline.value("track").toMap().value("id").toString();
    const auto current = subtitleTrackSnapshot(trackId);
    if (current.isEmpty() || !same(current, baseline)) { setError(QStringLiteral("字幕内容已变化，请重新打开后移除。")); return false; }
    auto candidate = m_draft;
    auto track = std::find_if(candidate.subtitleTracks.begin(), candidate.subtitleTracks.end(), [&](const auto& t) { return t.id == trackId; });
    if (track->segments.removeIf([&](const auto& s) { return s.id == segmentId; }) == 0) { setError(QStringLiteral("字幕段已不存在。")); return false; }
    track->revisionId = newId();
    candidate.subtitleTracks.removeIf([](const auto& t) { return t.segments.isEmpty(); });
    return commitAudioDraft(std::move(candidate), QStringLiteral("已移除字幕段，原对白与录音保持不变。"));
}
} // 命名空间 sceneforge::project
