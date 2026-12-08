#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QVariantList>
#include <QString>

namespace sceneforge::project {
inline constexpr qint64 maximumVisualImageBytes = 32LL * 1024 * 1024;
inline constexpr qint64 maximumVisualImagePixels = 16000000;
// 图片内容不可变，选择状态和来源说明保留在所属视觉参考中。
bool validateVisualAssets(const QJsonArray& assets, QString* error);
QString visualAssetFile(const QString& root, const QVariantMap& asset, bool verifyHash = true);
bool storeVisualImage(const QString& root, const QString& source, QVariantMap* asset, QString* error);
bool storeVisualImageBytes(const QString& root, const QByteArray& bytes,
                           QVariantMap* asset, QString* error);
} // 命名空间 sceneforge::project
