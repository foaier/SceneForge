#pragma once

#include <QStringList>
#include <QVariantList>

namespace sceneforge::documents {

// FDX 只给出待审核类型；扩展数据按位置列出并保留在原件。
struct FdxReadResult {
    QVariantList blocks;
    QStringList warnings;
    QString errorCode;
};

FdxReadResult readFdx(const QString& path);

} // 命名空间 sceneforge::documents
