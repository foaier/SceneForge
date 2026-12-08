#pragma once
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace sceneforge::project {
// 替代素材是用户登记的备选；登记本身不会替换时间线或确认素材可播放。
struct SequenceReplacementMaterial {
    QString kind, assetId, referenceId, name, sha256;
    bool operator==(const SequenceReplacementMaterial&) const = default;
};

// 每个剪辑版本独立记录场次／镜头进度，保留失去来源的记录供用户处理。
struct SequenceProductionRecord {
    QString id, episodeId, targetKind, targetId, targetName, status, note, basisDigest;
    QList<SequenceReplacementMaterial> replacements;
    bool operator==(const SequenceProductionRecord&) const = default;
};

bool validateSequenceProductionRecords(const QList<SequenceProductionRecord>& records,
    QSet<QString>* identities, QString* error);
QString sequenceProductionStatusName(const QString& status);
} // 命名空间 sceneforge::project
