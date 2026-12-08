#include "sequencesubtitles.h"
#include "sequencelocks.h"
#include <algorithm>

namespace sceneforge::project {
bool setSequenceSubtitlePresentation(EditSequenceDraft* sequence, const QString& bindingId,
    bool visible, int direction, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!sequence || direction < -1 || direction > 1)
        return fail(QStringLiteral("请选择有效的字幕关联及上移、下移或原位操作。"));
    if (!validateEditSequence(*sequence, error)) return false;
    auto changed = *sequence;
    auto& links = changed.subtitleBindings;
    const auto found = std::find_if(links.begin(), links.end(), [&](const auto& item) { return item.id == bindingId; });
    if (found == links.end()) return fail(QStringLiteral("字幕关联已不存在。"));
    const auto index = std::distance(links.begin(), found);
    const auto target = index + direction;
    if (target < 0 || target >= links.size()) return fail(QStringLiteral("字幕关联已在该方向的边界，未改变显示状态或顺序。"));
    found->visible = visible;
    if (direction != 0) links.move(index, target);
    if (!validateSequenceLockedEdit(*sequence, changed, error)) return false;
    *sequence = std::move(changed);
    return true;
}
} // 命名空间 sceneforge::project
