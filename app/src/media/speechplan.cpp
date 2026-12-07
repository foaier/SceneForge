#include "speechplan.h"
#include <QXmlStreamWriter>
#include <cmath>

namespace sceneforge::media {
namespace {
bool integer(const QVariant& value, int minimum, int maximum)
{
    const auto type = value.metaType().id();
    const auto number = value.toDouble();
    return (type == QMetaType::Int || type == QMetaType::LongLong || type == QMetaType::Double)
        && std::isfinite(number) && std::floor(number) == number && number >= minimum && number <= maximum;
}
bool xmlText(const QString& text)
{
    for (qsizetype index = 0; index < text.size(); ++index) {
        const auto unit = text[index].unicode();
        if (QChar::isHighSurrogate(unit)) {
            if (++index == text.size() || !text[index].isLowSurrogate()) return false;
        } else if (QChar::isLowSurrogate(unit) || unit == 0xfffe || unit == 0xffff
                   || (unit < 0x20 && unit != 9 && unit != 10 && unit != 13)) return false;
    }
    return true;
}
}
bool validateSpeechPlan(const QVariantMap& plan, QString* error)
{
    if (plan.isEmpty()) return true;
    const auto fail = [&] { if (error) *error = QStringLiteral("朗读控制无效：须保留完整原文/语言，1–32 个有序片段，替代读法总长不超过 2000 字符；音高 -10 至 10，单处停顿 0–5000 毫秒，总停顿不超过 30 秒。"); return false; };
    if (plan.size() != 5 || plan.value("sourceText").metaType().id() != QMetaType::QString
        || plan.value("sourceLanguage").metaType().id() != QMetaType::QString
        || plan.value("segments").metaType().id() != QMetaType::QVariantList
        || !integer(plan.value("pitch"), -10, 10) || !integer(plan.value("pauseBeforeMs"), 0, 5000)) return fail();
    const auto text = plan.value("sourceText").toString(), language = plan.value("sourceLanguage").toString();
    const auto segments = plan.value("segments").toList();
    if (text.trimmed().isEmpty() || text.size() > 2000 || !xmlText(text) || language.trimmed().isEmpty()
        || language.size() > 80 || language != language.trimmed() || segments.isEmpty() || segments.size() > 32) return fail();
    QString original, spoken; int pause = plan.value("pauseBeforeMs").toInt();
    for (const auto& value : segments) {
        const auto segment = value.toMap();
        if (value.metaType().id() != QMetaType::QVariantMap || segment.size() != 4
            || segment.value("text").metaType().id() != QMetaType::QString || segment.value("spokenText").metaType().id() != QMetaType::QString
            || segment.value("emphasis").metaType().id() != QMetaType::Bool || !integer(segment.value("pauseAfterMs"), 0, 5000)) return fail();
        const auto source = segment.value("text").toString(), replacement = segment.value("spokenText").toString();
        if (source.isEmpty() || source.size() > 2000 || !xmlText(source) || replacement.size() > 2000 || !xmlText(replacement)
            || (!replacement.isEmpty() && replacement.trimmed().isEmpty())) return fail();
        original += source; spoken += replacement.isEmpty() ? source : replacement; pause += segment.value("pauseAfterMs").toInt();
    }
    if (original != text || spoken.trimmed().isEmpty() || spoken.size() > 2000 || pause > 30000) return fail();
    return true;
}
bool speechPlanMatches(const QVariantMap& plan, const QString& text, const QString& language)
{
    return plan.isEmpty() || (plan.value("sourceText") == text && plan.value("sourceLanguage").toString().compare(language.trimmed(), Qt::CaseInsensitive) == 0);
}
QVariantMap defaultSpeechPlan(const QString& text, const QString& language)
{
    return {{"sourceText", text}, {"sourceLanguage", language.trimmed()}, {"pitch", 0}, {"pauseBeforeMs", 0},
        {"segments", QVariantList{QVariantMap{{"text", text}, {"spokenText", ""}, {"emphasis", false}, {"pauseAfterMs", 0}}}}};
}
QString speechPlanSpokenText(const QVariantMap& plan)
{
    QString spoken;
    for (const auto& value : plan.value("segments").toList()) {
        const auto segment = value.toMap(); const auto replacement = segment.value("spokenText").toString();
        spoken += replacement.isEmpty() ? segment.value("text").toString() : replacement;
    }
    return spoken;
}
QString speechPlanXml(const QVariantMap& plan, QString* error)
{
    if (plan.isEmpty() || !validateSpeechPlan(plan, error)) return {};
    QString xml; QXmlStreamWriter writer(&xml);
    const auto silence = [&](int milliseconds) {
        if (!milliseconds) return;
        writer.writeEmptyElement("silence"); writer.writeAttribute("msec", QString::number(milliseconds));
    };
    writer.writeStartElement("pitch"); writer.writeAttribute("absmiddle", QString::number(plan.value("pitch").toInt()));
    silence(plan.value("pauseBeforeMs").toInt());
    for (const auto& value : plan.value("segments").toList()) {
        const auto segment = value.toMap(); const auto emphasized = segment.value("emphasis").toBool();
        const auto replacement = segment.value("spokenText").toString();
        if (emphasized) writer.writeStartElement("emph");
        // 所有台词和替代读法只作为字符数据，不能形成标签、文件或网络引用。
        writer.writeCharacters(replacement.isEmpty() ? segment.value("text").toString() : replacement);
        if (emphasized) writer.writeEndElement();
        silence(segment.value("pauseAfterMs").toInt());
    }
    writer.writeEndElement();
    if (writer.hasError()) { if (error) *error = QStringLiteral("无法编码朗读控制文本。"); return {}; }
    return xml;
}
}
