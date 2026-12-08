#pragma once
#include "decodedmediaprobe.h"
#include <QIODevice>
#include <QLockFile>

namespace sceneforge::media::proxycatalog {
// 存储与清理共用目录边界、锁和字节核验；不向界面暴露可任意删除的路径。
bool fail(QString* error, const QString& message);
bool plain(const QString& path, bool directory = false);
bool validId(const QString& id);
QString recordPath(const QString& root, const QString& assetId, int stream);
bool openRoot(const QString& root, bool create, QString* error);
bool transfer(const QString& path, const DecodedStreamProbe& expected, QIODevice* destination,
    const std::atomic_bool& cancelled, QString* error);
bool lockCatalog(const QString& root, QLockFile& lock, QString* error);
bool checkCapacity(const QString& root, qint64 additional, int addedEntries, QString* error);
} // 命名空间 sceneforge::media::proxycatalog
