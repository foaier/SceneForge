#include "directorywriteprobe.h"
#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>

namespace sceneforge::platform {
bool probeDirectoryWrite(const QString& directory, QString* error)
{
    const QFileInfo info(directory);
    if (!info.isDir() || info.isSymLink() || info.isJunction()) {
        if (error) *error = QStringLiteral("作品目录已不可访问或变为链接，修改未保存。请恢复原目录后重试。");
        return false;
    }
    QTemporaryFile probe(QDir(directory).filePath(QStringLiteral(".sceneforge-write-XXXXXX")));
    if (!probe.open() || probe.write("\0", 1) != 1 || !probe.flush()) {
        if (error) *error = QStringLiteral("作品目录当前无法写入，修改未保存。请检查目录权限和可用空间后重试。");
        return false;
    }
    if (!probe.remove()) {
        if (error) *error = QStringLiteral("无法清理作品目录的写入检查文件，修改未保存。请检查目录权限后重试。");
        return false;
    }
    return true;
}
} // 命名空间 sceneforge::platform
