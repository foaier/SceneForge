#include "sequencesubtitleoverlays.h"
#include "sequencesubtitles.h"
#include <QMap>

namespace sceneforge::project {
bool collectSequenceSubtitleOverlays(const ProjectDraft& draft, const EditSequenceDraft& sequence,
    QList<media::SequenceSubtitleOverlay>* output, QString* error)
{
    if (error) error->clear();
    if (!output) { if (error) *error = QStringLiteral("缺少字幕合成接收对象。"); return false; }
    const auto selection = sequenceSubtitleSelection(draft,sequence,0,86400LL*48000);
    if (!selection["ready"].toBool()) { if (error) *error = selection["error"].toString(); return false; }
    QMap<QString,QList<media::SequenceSubtitleCue>> grouped;
    for (const auto& value : selection["segments"].toList()) {
        const auto cue = value.toMap();
        grouped[cue["bindingId"].toString()].append({cue["id"].toString(),cue["text"].toString(),
            cue["firstSample"].toLongLong(),cue["endSample"].toLongLong(),cue["contentOffsetSamples"].toLongLong()});
    }
    QList<media::SequenceSubtitleOverlay> result;
    for (const auto& binding : sequence.subtitleBindings) if (grouped.contains(binding.id)) {
        const int order = int(grouped.size()-result.size()-1);
        const auto style = binding.style && binding.style->enabled ? *binding.style : defaultSequenceSubtitleStyle(order);
        result.append({binding.id,style,grouped[binding.id]});
    }
    if (!media::validateSequenceSubtitleOverlays(result,error)) return false;
    *output = std::move(result); return true;
}
}
