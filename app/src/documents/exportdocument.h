#pragma once

#include <QList>
#include <QString>
#include <QVariantMap>

namespace sceneforge::documents {

struct ExportParagraph {
    QString kind;
    QString text;
    bool pageBreakBefore = false;
};

// 仅包含用户选择交付的内容；格式写入器不会接触完整作品或未选择的备注。
struct ExportDocument {
    QString title;
    QString author;
    QString templateId;
    QList<ExportParagraph> paragraphs;
    QVariantMap toVariant() const;
    static bool fromVariant(const QVariantMap& data, ExportDocument* result, QString* error);
};

bool writeDocx(const ExportDocument& document, const QString& path, QString* error);
bool writePdf(const ExportDocument& document, const QString& path, QString* error);

} // 命名空间 sceneforge::documents
