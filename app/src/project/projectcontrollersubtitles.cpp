#include "projectcontroller.h"
#include "dialoguemedialink.h"
#include "../media/subtitlecues.h"
#include <QFile>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <atomic>

namespace sceneforge::project {
namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString localFilePath(const QString& value)
{
    const QUrl url(value);
    return url.isLocalFile() ? url.toLocalFile() : value;
}
bool same(const QVariantMap& a, const QVariantMap& b)
{ return QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
bool validKind(const QString& kind)
{ return QStringList{"dialogue", "transcript", "accessibility", "publishing"}.contains(kind); }
bool readSegmentValues(const QVariantMap& values, QString* text, qint64* start, qint64* end,
                       QString* speaker, QString* kind)
{
    if ((values.size() != 3 && values.size() != 5) || values.value("text").metaType().id() != QMetaType::QString
        || !readAudioInteger(values.value("startMilliseconds"), start)
        || !readAudioInteger(values.value("endMilliseconds"), end)
        || *start < 0 || *end <= *start || *end > 86400000) return false;
    *text = values.value("text").toString();
    *speaker = values.value("speakerLabel").toString().trimmed();
    *kind = values.contains("kind") ? values.value("kind").toString() : QStringLiteral("dialogue");
    if (*text != values.value("text").toString() || text->trimmed().isEmpty() || text->size() > 100000
        || speaker->size() > 200 || !validKind(*kind)) return false;
    return true;
}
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
bool ProjectController::createSubtitleTrack(const QString& language)
{
    if (!ensureNoPackageTask()) return false;
    const auto normalized = language.trimmed();
    if (normalized.isEmpty() || normalized.size() > 80) { setError(QStringLiteral("请输入有效字幕语言。")); return false; }
    SubtitleTrackDraft track; track.id = newId(); track.revisionId = newId();
    track.episodeId = currentEpisodeId(); track.language = normalized;
    auto candidate = m_draft; candidate.subtitleTracks.append(std::move(track));
    return commitAudioDraft(std::move(candidate), QStringLiteral("已创建空白字幕轨；可独立新增字幕，或稍后关联已核验的对白来源。"));
}
bool ProjectController::importSubtitleTrack(const QString& path, const QString& language, const QString& format)
{
    if (!ensureNoPackageTask()) return false;
    const QString normalizedLanguage = language.trimmed();
    if (normalizedLanguage.isEmpty() || normalizedLanguage.size() > 80 || (format != "srt" && format != "vtt")) {
        setError(QStringLiteral("请指定字幕语言及 SRT 或 WebVTT 格式。")); return false;
    }
    QFile file(localFilePath(path));
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 4 * 1024 * 1024) {
        setError(QStringLiteral("字幕文件无法读取，或超过 4 MiB 限制；现有字幕保持不变。")); return false;
    }
    std::atomic_bool cancelled{false};
    const auto parsed = media::readSubtitleCues(file.readAll(), format, cancelled);
    if (!parsed.success) { setError(parsed.error); return false; }
    auto candidate = m_draft;
    SubtitleTrackDraft track;
    track.id = newId(); track.revisionId = newId(); track.episodeId = currentEpisodeId();
    track.language = normalizedLanguage;
    for (const auto& cue : parsed.cues) {
        SubtitleSegmentDraft segment;
        segment.id = newId(); segment.revisionId = newId(); segment.text = cue.text;
        segment.sourceCueIdentifier = cue.identifier;
        segment.startMilliseconds = cue.startMilliseconds; segment.endMilliseconds = cue.endMilliseconds;
        track.segments.append(std::move(segment));
    }
    std::stable_sort(track.segments.begin(), track.segments.end(), [](const auto& a, const auto& b) {
        return a.startMilliseconds < b.startMilliseconds;
    });
    candidate.subtitleTracks.append(std::move(track));
    return commitAudioDraft(std::move(candidate), QStringLiteral("已导入独立字幕轨；未关联或覆盖对白、录音及其他字幕。"));
}
bool ProjectController::exportSubtitleTrack(const QString& trackId, const QString& path, const QString& format)
{
    if (format != "srt" && format != "vtt") { setError(QStringLiteral("请选择 SRT 或 WebVTT 导出格式。")); return false; }
    const auto snapshot = subtitleTrackSnapshot(trackId);
    if (snapshot.isEmpty()) { setError(QStringLiteral("字幕轨已不存在或不属于当前分集。")); return false; }
    QList<media::SubtitleCue> cues;
    const auto track = snapshot.value("track").toMap();
    for (const auto& value : track.value("segments").toList()) {
        const auto segment = value.toMap();
        media::SubtitleCue cue;
        cue.startMilliseconds = segment.value("startMilliseconds").toLongLong();
        cue.endMilliseconds = segment.value("endMilliseconds").toLongLong();
        cue.text = segment.value("text").toString();
        cue.identifier = segment.value("sourceCueIdentifier").toString();
        cues.append(std::move(cue));
    }
    QByteArray bytes; QString error;
    if (!media::writeSubtitleCues(cues, format, &bytes, &error)) { setError(error); return false; }
    QSaveFile file(localFilePath(path));
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        setError(QStringLiteral("字幕文件写入失败，目标文件保持原样：") + file.errorString()); return false;
    }
    setOperationMessage(QStringLiteral("字幕已导出为 UTF-8 %1；说话人、字幕用途和剪辑样式属于项目数据，不包含在纯文本字幕交换文件中。")
        .arg(format.toUpper()));
    return true;
}
bool ProjectController::createSubtitleSegment(const QVariantMap& baseline, const QVariantMap& values)
{
    if (!ensureNoPackageTask()) return false;
    const auto trackId = baseline.value("track").toMap().value("id").toString();
    const auto current = subtitleTrackSnapshot(trackId);
    if (current.isEmpty() || !same(current, baseline)) { setError(QStringLiteral("字幕轨已变化，请重新打开后再新增字幕。")); return false; }
    QString text, speaker, kind; qint64 start = 0, end = 0;
    if (!readSegmentValues(values, &text, &start, &end, &speaker, &kind)) {
        setError(QStringLiteral("请填写有效文字、说话人、字幕用途和不超过 24 小时的整数毫秒范围。")); return false;
    }
    auto candidate = m_draft;
    auto track = std::find_if(candidate.subtitleTracks.begin(), candidate.subtitleTracks.end(), [&](const auto& item) { return item.id == trackId; });
    if (track == candidate.subtitleTracks.end()) { setError(QStringLiteral("字幕轨已不存在。")); return false; }
    SubtitleSegmentDraft segment;
    segment.id = newId(); segment.revisionId = newId(); segment.text = text; segment.speakerLabel = speaker; segment.kind = kind;
    segment.startMilliseconds = start; segment.endMilliseconds = end;
    track->segments.append(segment); track->revisionId = newId();
    std::stable_sort(track->segments.begin(), track->segments.end(), [](const auto& a, const auto& b) { return a.startMilliseconds < b.startMilliseconds; });
    return commitAudioDraft(std::move(candidate), QStringLiteral("已新增独立字幕段；未更改原对白或录音。"));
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
    QString text, speaker, kind;
    if (!readSegmentValues(values, &text, &start, &end, &speaker, &kind)) {
        setError(QStringLiteral("请填写有效文字、说话人、字幕用途和整数毫秒起止时间。")); return false;
    }
    auto candidate = m_draft;
    auto track = std::find_if(candidate.subtitleTracks.begin(), candidate.subtitleTracks.end(), [&](const auto& t) { return t.id == trackId; });
    auto segment = std::find_if(track->segments.begin(), track->segments.end(), [&](const auto& s) { return s.id == segmentId; });
    if (segment == track->segments.end()) { setError(QStringLiteral("字幕段已不存在。")); return false; }
    if (segment->text != text || segment->startMilliseconds != start || segment->endMilliseconds != end
        || segment->speakerLabel != speaker || segment->kind != kind) {
        segment->text = text; segment->startMilliseconds = start; segment->endMilliseconds = end;
        segment->speakerLabel = speaker; segment->kind = kind;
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
bool ProjectController::splitSubtitleSegment(const QVariantMap& baseline, const QString& segmentId, qint64 at,
                                               const QString& firstText, const QString& secondText)
{
    if (!ensureNoPackageTask()) return false;
    const auto trackId = baseline.value("track").toMap().value("id").toString();
    const auto current = subtitleTrackSnapshot(trackId);
    if (current.isEmpty() || !same(current, baseline)) { setError(QStringLiteral("字幕轨已变化，请重新打开后再拆分。")); return false; }
    auto candidate = m_draft;
    auto track = std::find_if(candidate.subtitleTracks.begin(), candidate.subtitleTracks.end(), [&](const auto& item) { return item.id == trackId; });
    auto segment = std::find_if(track->segments.begin(), track->segments.end(), [&](const auto& item) { return item.id == segmentId; });
    if (segment == track->segments.end() || at <= segment->startMilliseconds || at >= segment->endMilliseconds
        || firstText.trimmed().isEmpty() || secondText.trimmed().isEmpty() || firstText.size() > 100000 || secondText.size() > 100000) {
        setError(QStringLiteral("拆分位置必须位于字幕起止之间，且两段文字均不能为空。")); return false;
    }
    auto second = *segment; second.id = newId(); second.revisionId = newId(); second.startMilliseconds = at; second.text = secondText;
    second.confirmedRevisionId.clear(); segment->text = firstText; segment->endMilliseconds = at; segment->revisionId = newId();
    segment->confirmedRevisionId.clear(); track->segments.insert(std::next(segment), second); track->revisionId = newId();
    return commitAudioDraft(std::move(candidate), QStringLiteral("字幕已拆分；两段均需复核时间、语义及配音关系。"));
}
bool ProjectController::mergeSubtitleWithNext(const QVariantMap& baseline, const QString& segmentId, const QString& mergedText)
{
    if (!ensureNoPackageTask()) return false;
    const auto trackId = baseline.value("track").toMap().value("id").toString();
    const auto current = subtitleTrackSnapshot(trackId);
    if (current.isEmpty() || !same(current, baseline)) { setError(QStringLiteral("字幕轨已变化，请重新打开后再合并。")); return false; }
    auto candidate = m_draft;
    auto track = std::find_if(candidate.subtitleTracks.begin(), candidate.subtitleTracks.end(), [&](const auto& item) { return item.id == trackId; });
    auto segment = std::find_if(track->segments.begin(), track->segments.end(), [&](const auto& item) { return item.id == segmentId; });
    if (segment == track->segments.end() || std::next(segment) == track->segments.end()) { setError(QStringLiteral("当前字幕后没有可合并的下一段。")); return false; }
    auto next = std::next(segment);
    if (segment->endMilliseconds > next->startMilliseconds || segment->dialogueId != next->dialogueId
        || segment->candidateId != next->candidateId || segment->speakerLabel != next->speakerLabel || segment->kind != next->kind
        || mergedText.trimmed().isEmpty() || mergedText.size() > 100000) {
        setError(QStringLiteral("只可合并不重叠且说话人、用途和来源相同的相邻字幕段。")); return false;
    }
    segment->endMilliseconds = next->endMilliseconds; segment->text = mergedText; segment->revisionId = newId();
    segment->confirmedRevisionId.clear(); track->segments.erase(next); track->revisionId = newId();
    return commitAudioDraft(std::move(candidate), QStringLiteral("相邻字幕已合并；请复核合并后的阅读时长与配音关系。"));
}
bool ProjectController::reorderSubtitleSegment(const QVariantMap& baseline, const QString& segmentId, int direction)
{
    if (direction != -1 && direction != 1) { setError(QStringLiteral("字幕排序方向无效。")); return false; }
    if (!ensureNoPackageTask()) return false;
    const auto trackId = baseline.value("track").toMap().value("id").toString();
    const auto current = subtitleTrackSnapshot(trackId);
    if (current.isEmpty() || !same(current, baseline)) { setError(QStringLiteral("字幕轨已变化，请重新打开后再排序。")); return false; }
    auto candidate = m_draft;
    auto track = std::find_if(candidate.subtitleTracks.begin(), candidate.subtitleTracks.end(), [&](const auto& item) { return item.id == trackId; });
    auto segment = std::find_if(track->segments.begin(), track->segments.end(), [&](const auto& item) { return item.id == segmentId; });
    if (segment == track->segments.end()) { setError(QStringLiteral("字幕段已不存在。")); return false; }
    auto neighbor = direction < 0 ? (segment == track->segments.begin() ? track->segments.end() : std::prev(segment)) : std::next(segment);
    if (neighbor == track->segments.end()) { setError(QStringLiteral("已到字幕轨排序边界。")); return false; }
    std::swap(segment->startMilliseconds, neighbor->startMilliseconds);
    std::swap(segment->endMilliseconds, neighbor->endMilliseconds);
    for (const auto& item : track->segments) for (const auto& other : track->segments)
        if (&item != &other && item.startMilliseconds < other.endMilliseconds && other.startMilliseconds < item.endMilliseconds) {
            setError(QStringLiteral("交换时间会与同轨字幕重叠，请通过编辑时间重新排序。")); return false;
        }
    segment->revisionId = newId(); neighbor->revisionId = newId();
    segment->confirmedRevisionId.clear(); neighbor->confirmedRevisionId.clear(); track->revisionId = newId();
    std::stable_sort(track->segments.begin(), track->segments.end(), [](const auto& a, const auto& b) { return a.startMilliseconds < b.startMilliseconds; });
    return commitAudioDraft(std::move(candidate), QStringLiteral("字幕顺序已调整；被移动段的配音对应关系需要复核。"));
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
