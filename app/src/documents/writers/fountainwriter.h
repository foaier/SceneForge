#pragma once

#include "../exportdocument.h"

namespace sceneforge::documents {

// 预览与写入复用同一转换，损失提示在确认前展示。
struct FountainOutput {
    QString text;
    QStringList warnings;
    QString error;
};
FountainOutput formatFountain(const ExportDocument& document);
bool writeFountain(const ExportDocument& document, const QString& path, QString* error);

} // 命名空间 sceneforge::documents
