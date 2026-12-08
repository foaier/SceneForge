#pragma once
#include "graphicanimation.h"
#include <QJsonObject>

namespace sceneforge::project {
QJsonObject graphicAnimationJson(const GraphicAnimation& animation);
// 严格解码，失败抛出异常；外层事务负责保留原对象。
GraphicAnimation readGraphicAnimation(const QJsonValue& value);
}
