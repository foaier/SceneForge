#include "shotdesign.h"

#include <array>
#include <cmath>

namespace sceneforge::project {
namespace {
struct TextField final {
    const char* key;
    QString ShotDesign::*member;
};
constexpr std::array<TextField, 10> fields{{
    {"shotSize", &ShotDesign::shotSize}, {"composition", &ShotDesign::composition},
    {"cameraAngle", &ShotDesign::cameraAngle}, {"cameraMovement", &ShotDesign::cameraMovement},
    {"subject", &ShotDesign::subject}, {"action", &ShotDesign::action},
    {"emotion", &ShotDesign::emotion}, {"soundNotes", &ShotDesign::soundNotes},
    {"visualToneDeviation", &ShotDesign::visualToneDeviation},
    {"visualToneDeviationReason", &ShotDesign::visualToneDeviationReason}
}};
} // 匿名命名空间

QJsonObject shotDesignToJson(const ShotDesign& design)
{
    QJsonObject result;
    for (const auto& field : fields) result.insert(QLatin1String(field.key), design.*field.member);
    result.insert(QStringLiteral("durationSeconds"), design.durationSeconds);
    return result;
}

bool validateShotDesign(const ShotDesign& design, QString* error)
{
    if (design.visualToneDeviation != QStringLiteral("none")
        && design.visualToneDeviation != QStringLiteral("intentional")) {
        if (error) *error = QStringLiteral("视觉基调偏离状态无效。 ");
        return false;
    }
    if (design.visualToneDeviationReason.size() > 4000) {
        if (error) *error = QStringLiteral("视觉基调偏离说明不能超过 4000 字。 ");
        return false;
    }
    if (design.visualToneDeviation == QStringLiteral("intentional")
        && design.visualToneDeviationReason.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("有意偏离作品视觉基调时，请记录创作理由。 ");
        return false;
    }
    if (!std::isfinite(design.durationSeconds) || design.durationSeconds < 0) {
        if (error) *error = QStringLiteral("预计时长必须是非负秒数，留空或填 0 表示待决定。");
        return false;
    }
    if (error) error->clear();
    return true;
}

bool readShotDesign(const QJsonObject& object, ShotDesign* design, QString* error)
{
    ShotDesign candidate;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.key() == QStringLiteral("durationSeconds")) {
            if (!it->isDouble()) {
                if (error) *error = QStringLiteral("预计时长必须是有效秒数。");
                return false;
            }
            candidate.durationSeconds = it->toDouble();
            continue;
        }
        bool recognized = false;
        for (const auto& field : fields) {
            if (it.key() != QLatin1String(field.key)) continue;
            if (!it->isString()) {
                if (error) *error = QStringLiteral("镜头设计字段必须是文本，原内容已保留。");
                return false;
            }
            candidate.*field.member = it->toString();
            recognized = true;
            break;
        }
        if (!recognized) {
            if (error) *error = QStringLiteral("存在当前版本无法识别的镜头设计字段，原内容已保留。");
            return false;
        }
    }
    if (!validateShotDesign(candidate, error)) return false;
    if (design) *design = candidate;
    return true;
}
} // 命名空间 sceneforge::project
