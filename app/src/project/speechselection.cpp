#include "speechselection.h"
#include <cmath>

namespace sceneforge::project {
bool validateSpeechSelection(const QVariantMap& selection, QString* error)
{
    if (selection.isEmpty()) return true;
    const auto fail = [&] { if (error) *error = QStringLiteral("系统声音选择的身份、语言或语速无效。"); return false; };
    if (selection.size() != 6) return fail();
    for (const auto& key : {"backend", "voiceId", "voiceName", "voiceLanguage", "engineId"})
        if (selection.value(key).metaType().id() != QMetaType::QString || selection.value(key).toString().trimmed().isEmpty()
            || selection.value(key).toString().size() > 512) return fail();
    const auto rate = selection.value("rate").toDouble();
    const auto type = selection.value("rate").metaType().id();
    if (selection.value("backend") != "windows_sapi_desktop"
        || (type != QMetaType::Int && type != QMetaType::LongLong && type != QMetaType::Double)
        || !std::isfinite(rate) || std::floor(rate) != rate || rate < -10 || rate > 10
        || !selection.value("voiceId").toString().startsWith("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices\\Tokens\\TTS_MS_", Qt::CaseInsensitive)
        || !QStringList{"{c64501f6-e6e6-451f-a150-25d0839bc510}", "{179f3d56-1b0b-42b2-a962-59b7ef59fe1b}"}.contains(selection.value("engineId").toString())) return fail();
    return true;
}
QVariantMap speechSelectionFromGeneration(const QVariantMap& generation)
{
    auto selection = generation;
    selection.remove("generatedAt"); selection.remove("limitationsAcknowledged");
    selection.remove("speechPlan");
    return selection;
}
}
