#pragma once

#include <QList>
#include <QString>

namespace sceneforge::documents {

// 读取限额仅约束输入和提取结果，不代表 PDFium 内部内存或运行时间上限。
struct PdfReadLimits {
    qint64 fileBytes = 32 * 1024 * 1024;
    int pages = 256;
    int charactersPerPage = 1000000;
    int totalCharacters = 4000000;
};

struct PdfTextPage {
    int number = 0;
    int unmappedCharacters = 0;
    QString text;
};

struct PdfReadResult {
    QString status;
    QString errorCode;
    QString message;
    QList<PdfTextPage> pages;

    bool succeeded() const { return errorCode.isEmpty(); }
};

// 仅供独立、串行读取进程使用；读取文件后按页返回文本，不推断场次或对白。
PdfReadResult readPdfText(const QString& path, const PdfReadLimits& limits = {});

} // 命名空间 sceneforge::documents
