#include "editsequence.h"
#include "sequencegroups.h"
#include "sequencelocks.h"
#include <QUuid>

namespace sceneforge::project {
namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
template<class Track, class Clip>
bool replace(EditSequenceDraft* sequence, const QString& expectedRevision, const QString& trackId,
             QList<Track> EditSequenceDraft::*member, const QList<Clip>& clips, QString* error)
{
    if (error) error->clear();
    if (!sequence || expectedRevision != sequence->revisionId || !validateEditSequence(*sequence, error)) {
        if (error && error->isEmpty()) *error = QStringLiteral("剪辑版本已变化，请重新查看后再修改。");
        return false;
    }
    auto candidate = *sequence;
    for (auto& track : candidate.*member) {
        if (track.id != trackId) continue;
        if (track.clips == clips) return true;
        track.clips = clips;
        pruneSequenceGroups(&candidate);
        candidate.revisionId = newId();
        if (!validateEditSequence(candidate, error) || !validateSequenceLockedEdit(*sequence, candidate, error)) return false;
        *sequence = std::move(candidate);
        return true;
    }
    if (error) *error = QStringLiteral("目标轨道已不存在。");
    return false;
}
}

bool replaceSequenceVideoClips(EditSequenceDraft* sequence, const QString& expectedRevision,
    const QString& trackId, const QList<SequenceVideoClip>& clips, QString* error)
{ return replace(sequence, expectedRevision, trackId, &EditSequenceDraft::videoTracks, clips, error); }

bool replaceSequenceAudioClips(EditSequenceDraft* sequence, const QString& expectedRevision,
    const QString& trackId, const QList<SequenceAudioClip>& clips, QString* error)
{ return replace(sequence, expectedRevision, trackId, &EditSequenceDraft::audioTracks, clips, error); }

bool forkEditSequenceVersion(const EditSequenceDraft& source, const QString& name,
    EditSequenceDraft* output, QString* error)
{
    if (error) error->clear();
    if (!output) { if (error) *error = QStringLiteral("缺少剪辑版本的接收对象。"); return false; }
    if (output == &source) { if (error) *error = QStringLiteral("复制版本必须保留原版本。"); return false; }
    if (!validateEditSequence(source, error)) return false;
    auto result = source;
    result.parentVersionId = source.versionId;
    result.versionId = newId();
    result.revisionId = newId();
    result.name = name;
    if (!validateEditSequence(result, error)) return false;
    *output = std::move(result);
    return true;
}

} // 命名空间 sceneforge::project
