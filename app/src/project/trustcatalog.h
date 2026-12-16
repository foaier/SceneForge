#pragma once
#include "projectdraft.h"
#include "projectinfo.h"
#include <QDate>

namespace sceneforge::project {
// 目录只读取已知对象与稳定引用，不从来源名称推断所有权或人物身份。
QVariantMap trustAssetCatalog(const ProjectInfo& info, const ProjectDraft& draft, const QVariantMap& provenance = {});
QString trustDigest(const QVariant& value);
QString trustContentDigest(const QVariantMap& asset);
QVariantMap defaultTrustRights();
bool validateTrustRights(const QVariantMap& values, const QString& key,
    const QVariantMap& catalog, const QVariantMap& records, QString* error);
QVariantMap assessTrustAsset(const QString& key, const QVariantMap& catalog,
    const QVariantMap& records, const QDate& today = QDate::currentDate());
}
