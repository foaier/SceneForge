#pragma once
#include "../media/frameboundary.h"
#include <QList>
#include <QString>

namespace sceneforge::project {
// 保存用户确认过的来源时间与时间线位置，不把片段裁短误判为内容失步。
struct SequenceSyncPoint {
    media::FrameBoundary timeline, source;
    bool operator==(const SequenceSyncPoint&) const = default;
};
struct SequenceSyncMember {
    QString contentId, sourceKey;
    SequenceSyncPoint point;
    bool operator==(const SequenceSyncMember&) const = default;
};
struct SequenceSyncGroup {
    QString id, name, referenceId;
    // 解除后保留基准，用户可以明确重新同步；不默默接受后续位置为新基准。
    bool linked = true;
    QList<SequenceSyncMember> members;
    bool operator==(const SequenceSyncGroup&) const = default;
};
}
