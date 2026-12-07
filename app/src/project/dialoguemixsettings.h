#pragma once
#include <QVariantMap>

namespace sceneforge::project {
// 只影响混合试听；原录音、候选比较和源信号检查均不应用此设置。
struct DialogueMixSettings {
    double gain = 1;
    bool muted = false;
    bool operator==(const DialogueMixSettings&) const = default;
};
bool validDialogueMixSettings(const DialogueMixSettings& settings);
bool decodeDialogueMixSettings(const QVariant& value, DialogueMixSettings* settings, QString* error);
QVariantMap dialogueMixSettingsMap(const DialogueMixSettings& settings);
}
