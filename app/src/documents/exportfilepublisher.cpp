#include "exportfilepublisher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

namespace sceneforge::documents {

bool publishExportFile(const QString& source, const QString& destination, QString* error)
{
    const QFileInfo target(destination);
    if (target.exists() || target.isSymLink() || target.fileName().isEmpty()) {
        *error = QStringLiteral("目标位置已有文件，不会覆盖；请选择新的文件名。"); return false;
    }
    const auto directory = QFileInfo(target.absolutePath()).canonicalFilePath();
    if (directory.isEmpty()) { *error = QStringLiteral("导出目录不存在，请重新选择。"); return false; }
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly) || input.size() <= 0 || input.size() > 64 * 1024 * 1024) {
        *error = QStringLiteral("生成文件无效或超过 64 MiB，未发布输出。"); return false;
    }
    QTemporaryFile temporary(QDir(directory).filePath(QStringLiteral(".sceneforge-export-XXXXXX")));
    if (!temporary.open()) { *error = QStringLiteral("无法写入导出目录，请检查权限和剩余空间。"); return false; }
    while (!input.atEnd()) {
        const auto chunk = input.read(1024 * 1024);
        if (chunk.isEmpty() || temporary.write(chunk) != chunk.size()) {
            *error = QStringLiteral("复制导出文件失败，未发布不完整文件。"); return false;
        }
    }
    if (input.error() != QFileDevice::NoError || !temporary.flush()) {
        *error = QStringLiteral("写入导出文件失败，未发布不完整文件。"); return false;
    }
    temporary.close();
    // 由临时文件对象自身重命名，确保 Windows 上释放其内部句柄后再移动。
    if (!temporary.rename(QDir(directory).filePath(target.fileName()))) {
        *error = QStringLiteral("发布导出文件失败，目标可能已被占用；已有文件保持不变。"); return false;
    }
    temporary.setAutoRemove(false);
    return true;
}

} // 命名空间 sceneforge::documents
