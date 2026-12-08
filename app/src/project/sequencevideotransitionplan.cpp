#include "sequencevideotransitionplan.h"
#include "sequencelocks.h"

#include <algorithm>

namespace sceneforge::project {
namespace {
bool overlaps(const SequenceTransitionWindow& a, const SequenceTransitionWindow& b)
{ return a.trackId == b.trackId && a.firstFrame < b.endFrame && b.firstFrame < a.endFrame; }
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
}

bool resolveSequenceActiveTransitions(const EditSequenceDraft& sequence, QList<ResolvedVideoTransition>* output, QString* error)
{
    if (error) error->clear();
    if (!output) return fail(error, QStringLiteral("缺少转场解析接收对象。"));
    QList<ResolvedVideoTransition> result;
    for (const auto& value : sequence.videoTransitions) if (value.enabled) {
        SequenceTransitionWindow window; QString reason;
        if (!resolveSequenceTransitionWindow(sequence, value, &window, &reason))
            return fail(error, QStringLiteral("转场“%1”需要复核：%2").arg(value.name, reason));
        for (const auto& previous : result) if (overlaps(window, previous.window))
            return fail(error, QStringLiteral("同一轨道的转场“%1”和“%2”范围重叠，请调整时长或关闭其中一项。")
                .arg(previous.value.name, value.name));
        result.append({value, std::move(window)});
    }
    *output = std::move(result); return true;
}

bool planSequenceVideoTransitions(const EditSequenceDraft& sequence, const QList<SequenceVideoTransition>& values,
                                  SequenceVideoTransitionPlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateEditSequence(sequence, error)) return false;
    auto candidate = sequence; candidate.videoTransitions = values;
    if (!validateEditSequence(candidate, error) || !validateSequenceLockedEdit(sequence, candidate, error)) return false;
    QList<ResolvedVideoTransition> ready; QStringList notices; QSet<QString> changed;
    for (const auto& value : values) {
        const auto old = std::find_if(sequence.videoTransitions.cbegin(), sequence.videoTransitions.cend(), [&](const auto& item) { return item.id == value.id; });
        if (old == sequence.videoTransitions.cend() || *old != value) changed.insert(value.id);
        if (!value.enabled) continue;
        SequenceTransitionWindow window; QString reason;
        if (!resolveSequenceTransitionWindow(candidate, value, &window, &reason)) {
            // 允许逐项关闭或移除失效转场；不能因为其他旧失效项仍在而阻止本次修复。
            if (changed.contains(value.id)) return fail(error, QStringLiteral("转场“%1”不能应用：%2").arg(value.name, reason));
            notices.append(QStringLiteral("转场“%1”仍需复核，播放前须处理或关闭：%2").arg(value.name, reason));
        } else ready.append({value, std::move(window)});
    }
    for (qsizetype i = 0; i < ready.size(); ++i) for (qsizetype j = i + 1; j < ready.size(); ++j)
        if (overlaps(ready[i].window, ready[j].window)) {
            const auto message = QStringLiteral("同轨转场“%1”与“%2”重叠，请调整时长或关闭其中一项。")
                .arg(ready[i].value.name, ready[j].value.name);
            if (changed.contains(ready[i].value.id) || changed.contains(ready[j].value.id)) return fail(error, message);
            notices.append(message);
        }
    notices.prepend(QStringLiteral("转场按片段切点两侧的时长读取原素材余量；不移动片段，不改变原件、声音或字幕。"));
    notices.append(QStringLiteral("每项转场可独立关闭和恢复。移动、裁剪或删除两端后须重新核对；来源不足时不补造边缘帧。"));
    *output = {std::move(candidate), std::move(notices)}; return true;
}

} // 命名空间 sceneforge::project
