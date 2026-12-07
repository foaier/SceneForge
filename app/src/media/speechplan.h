#pragma once
#include <QVariantMap>

namespace sceneforge::media {
// 朗读计划保留原文与语言；替代读法只影响生成，不覆盖对白正文。
bool validateSpeechPlan(const QVariantMap& plan, QString* error);
bool speechPlanMatches(const QVariantMap& plan, const QString& text, const QString& language);
QVariantMap defaultSpeechPlan(const QString& text, const QString& language);
QString speechPlanXml(const QVariantMap& plan, QString* error);
QString speechPlanSpokenText(const QVariantMap& plan);
}
