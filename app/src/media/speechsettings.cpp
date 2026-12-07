#include "speechsettings.h"
#include <QSettings>

namespace sceneforge::media {
SpeechSettings loadSpeechSettings()
{
    QSettings store;
    const auto saved = store.value("speech/windowsDesktop").toMap();
    const int rate = saved.value("rate").toInt();
    return {{saved.value("id").toString(), saved.value("name").toString(),
        saved.value("language").toString(), saved.value("engineId").toString()}, rate >= -10 && rate <= 10 ? rate : 0};
}
bool saveSpeechSettings(const SpeechSettings& settings, QString* error)
{
    QSettings store;
    const auto previous = store.value("speech/windowsDesktop");
    const auto& voice = settings.voice;
    store.setValue("speech/windowsDesktop", QVariantMap{{"id", voice.id}, {"name", voice.name},
        {"language", voice.language}, {"engineId", voice.engineId}, {"rate", settings.rate}});
    store.sync();
    if (store.status() == QSettings::NoError) return true;
    if (previous.isValid()) store.setValue("speech/windowsDesktop", previous);
    else store.remove("speech/windowsDesktop");
    store.sync();
    if (error) *error = QStringLiteral("本机语音默认设置未能保存，请检查配置目录权限。");
    return false;
}
}
