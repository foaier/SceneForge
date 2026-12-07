#pragma once

#include <QJsonObject>
#include <QString>

namespace sceneforge::project {

// 手工整理的场次信息；空文本表示待决定，不自动推断剧本或设定关系。
struct SceneBreakdown {
    QString location = QStringLiteral("");
    QString timeOfDay = QStringLiteral("");
    QString setting = QStringLiteral("");
    QString characters = QStringLiteral("");
    QString props = QStringLiteral("");
    QString actionSummary = QStringLiteral("");
    QString emotionalGoal = QStringLiteral("");
    // 留空沿用作品视觉基调；非空说明仅对本场生效的有意例外。
    QString visualToneException;
    bool operator==(const SceneBreakdown&) const = default;
};

QJsonObject sceneBreakdownToJson(const SceneBreakdown& breakdown);
bool readSceneBreakdown(const QJsonObject& object, SceneBreakdown* breakdown, QString* error);
bool validateSceneBreakdown(const SceneBreakdown& breakdown, QString* error);
QString sceneBreakdownDifference(const SceneBreakdown& previous, const SceneBreakdown& current);

} // 命名空间 sceneforge::project
