#include "scenebreakdown.h"

#include <QStringList>
#include <array>

namespace sceneforge::project {
namespace {
struct Field {
    const char* key;
    const char* label;
    QString SceneBreakdown::*member;
};
constexpr std::array<Field, 8> fields{{
    {"location", "地点", &SceneBreakdown::location},
    {"timeOfDay", "时间", &SceneBreakdown::timeOfDay},
    {"setting", "内外景", &SceneBreakdown::setting},
    {"characters", "出场角色", &SceneBreakdown::characters},
    {"props", "道具", &SceneBreakdown::props},
    {"actionSummary", "动作摘要", &SceneBreakdown::actionSummary},
    {"emotionalGoal", "情绪目标", &SceneBreakdown::emotionalGoal},
    {"visualToneException", "本场视觉基调例外", &SceneBreakdown::visualToneException}
}};
QString displayedValue(const QString& key, const QString& value)
{
    if (value.trimmed().isEmpty()) return key == QStringLiteral("visualToneException")
        ? QStringLiteral("沿用作品视觉基调") : QStringLiteral("待决定");
    if (key == QStringLiteral("setting")) {
        if (value == QStringLiteral("interior")) return QStringLiteral("内景");
        if (value == QStringLiteral("exterior")) return QStringLiteral("外景");
        if (value == QStringLiteral("mixed")) return QStringLiteral("内外景结合");
    }
    return value;
}
} // 匿名命名空间

QJsonObject sceneBreakdownToJson(const SceneBreakdown& breakdown)
{
    QJsonObject result;
    for (const auto& field : fields) {
        // 可选字段不填时保持旧场次快照形态，避免旧作品无修改便产生差异。
        if (field.member == &SceneBreakdown::visualToneException
            && breakdown.visualToneException.isEmpty()) continue;
        result.insert(QLatin1String(field.key), breakdown.*field.member);
    }
    return result;
}

bool validateSceneBreakdown(const SceneBreakdown& breakdown, QString* error)
{
    if (!breakdown.setting.isEmpty() && breakdown.setting != QStringLiteral("interior")
        && breakdown.setting != QStringLiteral("exterior") && breakdown.setting != QStringLiteral("mixed")) {
        if (error) *error = QStringLiteral("内外景选项无效，场次信息未修改。");
        return false;
    }
    if (error) error->clear();
    if (breakdown.visualToneException.size() > 4000) {
        if (error) *error = QStringLiteral("本场视觉基调例外不得超过 4000 字，场次信息未修改。");
        return false;
    }
    return true;
}

bool readSceneBreakdown(const QJsonObject& object, SceneBreakdown* breakdown, QString* error)
{
    SceneBreakdown candidate;
    for (auto it = object.begin(); it != object.end(); ++it) {
        bool recognized = false;
        for (const auto& field : fields) {
            if (it.key() != QLatin1String(field.key)) continue;
            if (!it->isString()) {
                if (error) *error = QStringLiteral("场次信息字段必须是文本，原内容已保留。");
                return false;
            }
            candidate.*field.member = it->toString();
            recognized = true;
            break;
        }
        if (!recognized) {
            if (error) *error = QStringLiteral("存在无法识别的场次信息字段，原内容已保留。");
            return false;
        }
    }
    if (!validateSceneBreakdown(candidate, error)) return false;
    if (breakdown) *breakdown = candidate;
    return true;
}

QString sceneBreakdownDifference(const SceneBreakdown& previous, const SceneBreakdown& current)
{
    QStringList changes;
    for (const auto& field : fields) {
        if (previous.*field.member == current.*field.member) continue;
        changes.append(QStringLiteral("%1：%2 → %3").arg(QString::fromUtf8(field.label),
            displayedValue(QLatin1String(field.key), previous.*field.member),
            displayedValue(QLatin1String(field.key), current.*field.member)));
    }
    return changes.join(QLatin1Char('\n'));
}
} // 命名空间 sceneforge::project
