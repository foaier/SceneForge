#pragma once
#include <QString>
#include <QStringList>

namespace sceneforge::project {
// 机位引用原片段，同步基准沿用明确确认的同步组；输出轨保存独立剪辑。
struct SequenceMulticamGroup {
    QString id, name, syncGroupId, audioId, outputTrackId;
    QStringList cameraIds;
    bool operator==(const SequenceMulticamGroup&) const = default;
};
// 复制、拆分与裁剪保留所选机位身份，普通替换可明确改为其他来源。
struct SequenceMulticamOrigin {
    QString groupId, cameraId;
    bool operator==(const SequenceMulticamOrigin&) const = default;
};
} // 命名空间 sceneforge::project
