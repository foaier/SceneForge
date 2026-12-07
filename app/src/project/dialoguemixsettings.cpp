#include "dialoguemixsettings.h"
#include <cmath>

namespace sceneforge::project {
bool validDialogueMixSettings(const DialogueMixSettings& settings)
{ return std::isfinite(settings.gain) && settings.gain >= 0 && settings.gain <= 4; }
bool decodeDialogueMixSettings(const QVariant& value, DialogueMixSettings* settings, QString* error)
{
    const auto map = value.toMap();
    const auto gain = map.value("gain");
    const auto type = gain.metaType().id();
    const DialogueMixSettings decoded{gain.toDouble(), map.value("muted").toBool()};
    if (value.metaType().id() != QMetaType::QVariantMap || map.size() != 2
        || (type != QMetaType::Double && type != QMetaType::Int && type != QMetaType::LongLong)
        || map.value("muted").metaType().id() != QMetaType::Bool || !validDialogueMixSettings(decoded)) {
        if (error) *error = QStringLiteral("对白混音音量须为 0–4 倍，静音须为开关值。");
        return false;
    }
    *settings = decoded;
    return true;
}
QVariantMap dialogueMixSettingsMap(const DialogueMixSettings& settings)
{ return {{"gain", settings.gain}, {"muted", settings.muted}}; }
}
