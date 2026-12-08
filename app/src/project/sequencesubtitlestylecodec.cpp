#include "sequencesubtitlestylecodec.h"
#include "graphicanimationcodec.h"
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
QJsonObject sequenceSubtitleStyleJson(const SequenceSubtitleStyle& style)
{
    return {{"enabled",style.enabled},{"x",style.x},{"y",style.y},{"width",style.width},{"height",style.height},
        {"color",style.color},{"background",style.background},{"fontFamily",style.fontFamily},
        {"fontSize",style.fontSize},{"bold",style.bold},{"alignment",style.alignment},
        {"animation",style.animation ? QJsonValue(graphicAnimationJson(*style.animation)) : QJsonValue::Null}};
}
SequenceSubtitleStyle readSequenceSubtitleStyle(const QJsonValue& value)
{
    const auto check = [](bool ok) { if (!ok) throw std::invalid_argument("字幕样式字段或参数无效。"); };
    check(value.isObject()); const auto object = value.toObject();
    check(object.keys() == QStringList{"alignment","animation","background","bold","color","enabled","fontFamily","fontSize","height","width","x","y"});
    const auto number = [&](const char* key) { check(object[key].isDouble() && std::isfinite(object[key].toDouble())); return object[key].toDouble(); };
    const auto text = [&](const char* key) { check(object[key].isString()); return object[key].toString(); };
    check(object["enabled"].isBool() && object["bold"].isBool());
    SequenceSubtitleStyle result; result.enabled = object["enabled"].toBool(); result.bold = object["bold"].toBool();
    result.x = number("x"); result.y = number("y"); result.width = number("width"); result.height = number("height");
    result.fontSize = number("fontSize"); result.color = text("color"); result.background = text("background");
    result.fontFamily = text("fontFamily"); result.alignment = text("alignment");
    if (!object["animation"].isNull()) result.animation = readGraphicAnimation(object["animation"]);
    QString error;
    if (!validateSequenceSubtitleStyle(result,&error)) throw std::invalid_argument(error.toStdString());
    return result;
}
}
