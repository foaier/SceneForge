#pragma once

#include "projectdraft.h"

#include <QString>

namespace sceneforge::project {

bool isShotMediaType(const QString& mediaType);
bool isShotMediaUsage(const QString& mediaType, const QString& usage);
bool validateMediaAsset(const MediaAssetDraft& asset, QString* error);
QString shotMediaAssetFile(const QString& projectRoot, const MediaAssetDraft& asset);
bool storeShotMediaAsset(const QString& projectRoot,
                         const QString& sourcePath,
                         const QString& mediaType,
                         MediaAssetDraft* asset,
                         QString* error);

} // namespace sceneforge::project
