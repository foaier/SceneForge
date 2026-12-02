#pragma once

#include <QStringList>
#include <QVariantList>

namespace sceneforge::documents {

// 语法识别只生成待审核建议；注释、删稿和大纲保留原文，默认不采用。
struct FountainReadResult {
    QVariantList blocks;
    QStringList warnings;
    QString errorCode;
};

FountainReadResult readFountain(const QString& path);

} // 命名空间 sceneforge::documents
