#pragma once
#include <QVariantMap>

namespace sceneforge::project {
bool validateSpeechSelection(const QVariantMap& selection, QString* error);
QVariantMap speechSelectionFromGeneration(const QVariantMap& generation);
}
