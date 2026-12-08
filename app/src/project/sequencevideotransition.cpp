#include "sequencetransitionwindow.h"
#include "sequencehandles.h"

#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
bool validId(const QString& value) { return !QUuid(value).isNull() && QUuid(value).toString(QUuid::WithoutBraces) == value; }
void require(bool value, const QString& message) { if (!value) throw std::invalid_argument(message.toUtf8().toStdString()); }
struct Located {
    const SequenceVideoClip* clip = nullptr;
    QString trackId;
};
Located locate(const EditSequenceDraft& sequence, const QString& id)
{
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips)
        if (clip.id == id) return {&clip, track.id};
    return {};
}
SequenceVideoClip extend(const SequenceVideoClip& source, media::FrameRate rate, qint64 first, qint64 end)
{
    const auto last = source.startFrame + sequenceVideoFrameCount(source, rate);
    const auto result = trimSequenceClip(source, {std::min(source.startFrame, first), std::max(last, end)}, rate);
    require(validSequenceVideoWindow(result, rate), QStringLiteral("转场所需的原素材余量不足；请缩短时长、调整切点或重新选择素材范围。"));
    return result;
}
}

bool validSequenceTransitionKind(const QString& kind)
{
    return kind == "dissolve" || kind == "black" || kind == "wipeLeft" || kind == "wipeRight" || kind == "wipeUp" || kind == "wipeDown";
}
bool validateSequenceTransitionMetadata(const SequenceVideoTransition& value, QString* error)
{
    if (error) error->clear();
    try {
        require(validId(value.id) && !value.name.trimmed().isEmpty() && value.name.size() <= 120
            && !value.name.contains(QChar::Null) && validSequenceTransitionKind(value.kind),
            QStringLiteral("转场身份、名称或类型无效。"));
        require((!value.leftClipId.isEmpty() || !value.rightClipId.isEmpty()) && value.leftClipId != value.rightClipId
            && (value.leftClipId.isEmpty() || validId(value.leftClipId)) && (value.rightClipId.isEmpty() || validId(value.rightClipId)),
            QStringLiteral("转场须引用一个画面边缘或两个不同的画面片段。"));
        require(media::validFrameBoundary(value.before) && media::validFrameBoundary(value.after)
            && value.before.numerator >= 0 && value.after.numerator >= 0
            && (value.before.numerator > 0 || value.after.numerator > 0), QStringLiteral("转场时长须为正，切点两侧不能为负。"));
        if (value.leftClipId.isEmpty() || value.rightClipId.isEmpty())
            require(value.kind == "dissolve" && (value.leftClipId.isEmpty() ? value.before.numerator == 0 : value.after.numerator == 0),
                QStringLiteral("单片段边缘使用淡入或淡出，范围须在片段内部。"));
        return true;
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}

bool validateSequenceVideoTransitions(const QList<SequenceVideoTransition>& values, QSet<QString>* identities, QString* error)
{
    if (error) error->clear();
    if (!identities || values.size() > 256) {
        if (error) *error = QStringLiteral("每个剪辑版本最多保存 256 个画面转场。"); return false;
    }
    auto ids = *identities;
    for (const auto& value : values) {
        if (!validateSequenceTransitionMetadata(value, error)) return false;
        if (ids.contains(value.id)) { if (error) *error = QStringLiteral("转场身份与其他剪辑内容重复。"); return false; }
        ids.insert(value.id);
    }
    *identities = std::move(ids); return true;
}

bool resolveSequenceTransitionWindow(const EditSequenceDraft& sequence, const SequenceVideoTransition& value,
                                     SequenceTransitionWindow* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateSequenceTransitionMetadata(value, error)) return false;
    try {
        const auto left = locate(sequence, value.leftClipId), right = locate(sequence, value.rightClipId);
        require((value.leftClipId.isEmpty() || left.clip) && (value.rightClipId.isEmpty() || right.clip),
            QStringLiteral("转场引用的画面片段已移除，请重新选择两端或关闭此转场。"));
        require(!left.clip || !right.clip || left.trackId == right.trackId, QStringLiteral("片段间转场的两端须位于同一画面轨道。"));
        const auto rate = sequence.frameRate; const media::FrameTime clock(rate);
        const auto cut = left.clip ? left.clip->startFrame + sequenceVideoFrameCount(*left.clip, rate) : right.clip->startFrame;
        require(!left.clip || !right.clip || cut == right.clip->startFrame, QStringLiteral("转场两端已不相邻，请调整切点或关闭此转场。"));
        const auto before = media::frameAtBoundary(value.before, rate), after = media::frameAtBoundary(value.after, rate);
        require(before >= 0 && after >= 0 && before + after >= 2 && before <= cut && after <= clock.maximumFrame() - cut,
            QStringLiteral("当前帧率下转场须至少两帧，并位于版本有效时间范围内。"));
        SequenceTransitionWindow result{left.clip ? left.trackId : right.trackId, cut - before, cut + after, {}, {}};
        require(!left.clip || result.firstFrame >= left.clip->startFrame, QStringLiteral("转场前半段超过前一片段长度。"));
        require(!right.clip || result.endFrame <= right.clip->startFrame + sequenceVideoFrameCount(*right.clip, rate),
            QStringLiteral("转场后半段超过后一片段长度。"));
        // 透明度为零的端点不读取对应来源。黑场两侧也只申请各自实际可见的余量。
        const auto span = result.endFrame - result.firstFrame - 1;
        const auto leftEnd = value.kind == "black" ? result.firstFrame + (span + 1) / 2 : result.endFrame - 1;
        const auto rightFirst = value.kind == "black" ? result.firstFrame + span / 2 + 1 : result.firstFrame + 1;
        if (left.clip) result.left = extend(*left.clip, rate, result.firstFrame, leftEnd);
        if (right.clip) result.right = extend(*right.clip, rate, rightFirst, result.endFrame);
        *output = std::move(result); return true;
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}

} // 命名空间 sceneforge::project
