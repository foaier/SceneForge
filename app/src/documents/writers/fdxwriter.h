#pragma once

#include "../exportdocument.h"

namespace sceneforge::documents {

struct FdxOutput {
    QByteArray bytes;
    QString preview;
    QStringList warnings;
    QString error;
};

// 同一转换同时生成正文预览与 XML，确保确认后不会重新选择内容。
FdxOutput formatFdx(const ExportDocument& document);
bool writeFdx(const ExportDocument& document, const QString& path, QString* error);

} // 命名空间 sceneforge::documents
