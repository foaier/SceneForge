#include "biblecatalog.h"

#include <QHash>
#include <QSet>

namespace sceneforge::project::biblecatalog {
namespace {

const QHash<QString, QStringList>& detailFields()
{
    static const QHash<QString, QStringList> fields = {
        {QStringLiteral("project_position"),
         {QStringLiteral("corePromise"), QStringLiteral("intendedAudience"),
          QStringLiteral("appeal"), QStringLiteral("overallTone")}},
        {QStringLiteral("story_rule"),
         {QStringLiteral("rule"), QStringLiteral("consequence"),
          QStringLiteral("exceptions")}},
        {QStringLiteral("era"),
         {QStringLiteral("timePeriod"), QStringLiteral("socialContext"),
          QStringLiteral("technologyLevel")}},
        {QStringLiteral("character"),
         {QStringLiteral("identity"), QStringLiteral("goal"), QStringLiteral("motivation"),
          QStringLiteral("conflict"), QStringLiteral("experience"),
          QStringLiteral("personality"), QStringLiteral("speechStyle"),
          QStringLiteral("appearance"), QStringLiteral("costume"),
          QStringLiteral("hairstyle"), QStringLiteral("ageAppearance"),
          QStringLiteral("bodyType"), QStringLiteral("signatureFeatures"),
          QStringLiteral("relationships"), QStringLiteral("growth")}},
        {QStringLiteral("location"),
         {QStringLiteral("function"), QStringLiteral("timeConditions"),
          QStringLiteral("visualFeatures"), QStringLiteral("availableProps"),
          QStringLiteral("limitations")}},
        {QStringLiteral("relationship"),
         {QStringLiteral("parties"), QStringLiteral("relationshipType"),
          QStringLiteral("history"), QStringLiteral("tension"), QStringLiteral("change")}},
        {QStringLiteral("prop"),
         {QStringLiteral("function"), QStringLiteral("appearance"),
          QStringLiteral("owner"), QStringLiteral("constraints")}},
        {QStringLiteral("visual_tone"),
         {QStringLiteral("palette"), QStringLiteral("style"), QStringLiteral("lighting"),
          QStringLiteral("camera"), QStringLiteral("references")}},
        {QStringLiteral("continuity_fact"),
         {QStringLiteral("fact"), QStringLiteral("scope"), QStringLiteral("verification"),
          QStringLiteral("relatedItems")}},
        {QStringLiteral("localization_term"),
         {QStringLiteral("sourceLanguage"), QStringLiteral("targetLanguage"),
          QStringLiteral("translatedTerm"), QStringLiteral("tone"), QStringLiteral("usageNotes")}}
    };
    return fields;
}

} // namespace

QStringList itemTypes()
{
    return detailFields().keys();
}

QStringList detailFieldKeys(const QString& itemType)
{
    return detailFields().value(itemType);
}

bool isItemType(const QString& itemType)
{
    return detailFields().contains(itemType);
}

bool isDetailField(const QString& itemType, const QString& field)
{
    return detailFieldKeys(itemType).contains(field);
}

bool isCertaintyStatus(const QString& status)
{
    static const QSet<QString> statuses = {
        QStringLiteral("confirmed"), QStringLiteral("provisional"),
        QStringLiteral("undecided"), QStringLiteral("immutable")
    };
    return statuses.contains(status);
}

QString identityKey(const QString& itemType, const QString& name, const QVariantMap& details)
{
    const auto append = [](QString* key, const QString& value) {
        *key += QString::number(value.size()) + QLatin1Char(':') + value;
    };
    QString result;
    append(&result, itemType.trimmed().toCaseFolded());
    append(&result, name.trimmed().toCaseFolded());
    if (itemType == QStringLiteral("localization_term")) {
        append(&result, details.value(QStringLiteral("sourceLanguage")).toString().trimmed().toCaseFolded());
        append(&result, details.value(QStringLiteral("targetLanguage")).toString().trimmed().toCaseFolded());
    }
    return result;
}

} // namespace sceneforge::project::biblecatalog
