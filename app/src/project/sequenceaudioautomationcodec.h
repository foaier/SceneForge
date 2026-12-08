#pragma once
#include "sequenceaudioautomation.h"
#include <QJsonObject>

namespace sceneforge::project {
QJsonObject audioEnvelopeJson(const media::AudioEnvelope& envelope);
media::AudioEnvelope readAudioEnvelope(const QJsonValue& value);
QJsonObject sequenceAudioAutomationJson(const SequenceAudioAutomation& automation);
SequenceAudioAutomation readSequenceAudioAutomation(const QJsonValue& value);
} // 命名空间 sceneforge::project
