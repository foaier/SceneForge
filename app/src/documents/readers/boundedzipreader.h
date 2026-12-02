#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>

namespace sceneforge::documents {

// 验证用限额，不是产品规格；容器始终只读且不解压到文件系统。
struct ZipReadLimits {
    qint64 archiveBytes = 32 * 1024 * 1024;
    qint64 entryBytes = 8 * 1024 * 1024;
    qint64 totalBytes = 64 * 1024 * 1024;
    int entries = 2048;
    int expansionRatio = 200;
};

struct ZipReadResult {
    QString errorCode;
    QMap<QString, QByteArray> parts;
    bool succeeded() const { return errorCode.isEmpty(); }
};

ZipReadResult readBoundedZip(const QString& path, const ZipReadLimits& limits = {});

} // 命名空间 sceneforge::documents
