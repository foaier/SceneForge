#pragma once

#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace sceneforge::project::biblecatalog {

// 集中定义创作圣经类型、字段和状态，供界面控制器与存储校验共同使用。
QStringList itemTypes();
QStringList detailFieldKeys(const QString& itemType);
bool isItemType(const QString& itemType);
bool isDetailField(const QString& itemType, const QString& field);
bool isCertaintyStatus(const QString& status);
QString identityKey(const QString& itemType, const QString& name, const QVariantMap& details);

} // namespace sceneforge::project::biblecatalog
