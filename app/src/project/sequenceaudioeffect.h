#pragma once

#include <QList>
#include <QMap>
#include <QString>

namespace sceneforge::project {
struct SequenceAudioEffect {
    QString id;
    QString kind;
    bool enabled = true;
    QMap<QString, double> parameters;
    bool operator==(const SequenceAudioEffect&) const = default;
};

struct SequenceAudioEffectParameter {
    double initial = 0;
    double minimum = 0;
    double maximum = 1;
};

QMap<QString, SequenceAudioEffectParameter> sequenceAudioEffectParameters(const QString& kind);
SequenceAudioEffect defaultSequenceAudioEffect(const QString& kind, const QString& id);
bool validateSequenceAudioEffects(const QList<SequenceAudioEffect>& effects, QString* error);
}
