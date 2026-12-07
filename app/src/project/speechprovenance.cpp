#include "speechprovenance.h"
#include "speechselection.h"
#include "../media/speechplan.h"
#include <QDateTime>

namespace sceneforge::project {
bool validateSpeechProvenance(const QVariantMap& value, QString* error)
{
    if (value.isEmpty()) return true;
    const auto invalid = [&] { if (error) *error = QStringLiteral("语音生成来源或参数记录无效。"); return false; };
    if (value.size() != 8 + (value.contains("speechPlan") ? 1 : 0)) return invalid();
    if (value.contains("speechPlan") && (value.value("speechPlan").metaType().id() != QMetaType::QVariantMap
        || value.value("speechPlan").toMap().isEmpty() || !media::validateSpeechPlan(value.value("speechPlan").toMap(), error))) return invalid();
    if (!validateSpeechSelection(speechSelectionFromGeneration(value), error)) return false;
    if (value.value("limitationsAcknowledged").metaType().id() != QMetaType::Bool
        || !value.value("limitationsAcknowledged").toBool()
        || value.value("generatedAt").metaType().id() != QMetaType::QString || value.value("generatedAt").toString().size() > 512
        || !QDateTime::fromString(value.value("generatedAt").toString(), Qt::ISODateWithMs).isValid()) return invalid();
    return true;
}
}
