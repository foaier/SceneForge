#pragma once
#include <QString>
#include <QStringList>

namespace sceneforge::project {
// 单元身份记录复用来源；每个分组保留独立成员快照，不通过共享引用隐式修改其他版本。
struct SequenceContentGroup {
    QString id, unitId, name, kind, sourceId;
    QStringList memberIds;
    bool operator==(const SequenceContentGroup&) const = default;
};
} // 命名空间 sceneforge::project
