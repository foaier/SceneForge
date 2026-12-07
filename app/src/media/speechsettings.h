#pragma once
#include "../platform/nativespeech.h"

namespace sceneforge::media {
struct SpeechSettings {
    platform::NativeSpeechVoice voice;
    int rate = 0;
};
SpeechSettings loadSpeechSettings();
bool saveSpeechSettings(const SpeechSettings& settings, QString* error);
}
