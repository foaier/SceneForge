#pragma once

#include "boundedzipreader.h"

#include <QList>
#include <QStringList>

namespace sceneforge::documents {

struct DocxTextRun {
    QString text;
    QString kind; // normal、inserted、deleted 或 field_instruction，不自动接受修订。
};

struct DocxParagraph {
    QString styleId;
    bool inTable = false;
    QList<DocxTextRun> runs;
};

struct DocxInspection {
    QString errorCode;
    QString mainPart;
    int partCount = 0;
    QList<DocxParagraph> paragraphs;
    QStringList warnings;
    bool succeeded() const { return errorCode.isEmpty(); }
};

// 只列出可观察的结构与需校正内容，不把 Word 样式名称推断为正式剧本类型。
DocxInspection inspectDocx(const QString& path, const ZipReadLimits& limits = {});

} // 命名空间 sceneforge::documents
