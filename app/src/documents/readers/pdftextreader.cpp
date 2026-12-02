#include "pdftextreader.h"

#include <QFile>

#include <fpdf_text.h>
#include <fpdfview.h>

#include <memory>
#include <string>
#include <type_traits>

namespace sceneforge::documents {
namespace {

class PdfiumSession final {
public:
    PdfiumSession() { FPDF_InitLibrary(); }
    ~PdfiumSession() { FPDF_DestroyLibrary(); }
    PdfiumSession(const PdfiumSession&) = delete;
    PdfiumSession& operator=(const PdfiumSession&) = delete;
};

template <typename Handle, auto Close>
using PdfHandle = std::unique_ptr<std::remove_pointer_t<Handle>, decltype(Close)>;

PdfReadResult failure(const QString& code, const QString& message)
{
    // 后续页失败时也不返回已读页，避免把部分提取误报为成功。
    return {QStringLiteral("error"), code, message, {}};
}

} // 匿名命名空间

PdfReadResult readPdfText(const QString& path, const PdfReadLimits& limits)
{
    if (limits.fileBytes <= 0 || limits.pages <= 0 || limits.charactersPerPage <= 0
        || limits.totalCharacters <= 0) {
        return failure(QStringLiteral("invalid_limits"), QStringLiteral("读取限额必须为正数。"));
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return failure(QStringLiteral("io"), QStringLiteral("无法读取源文件。"));
    }
    if (file.size() > limits.fileBytes) {
        return failure(QStringLiteral("file_limit"), QStringLiteral("文件超过当前读取限额。"));
    }
    // 有界读取同时覆盖检查大小之后文件增长的情形；内存一直保留到文档关闭。
    QByteArray bytes = file.read(limits.fileBytes);
    if (file.error() != QFileDevice::NoError) {
        return failure(QStringLiteral("io"), QStringLiteral("源文件读取失败。"));
    }
    if (!file.atEnd()) {
        return failure(QStringLiteral("file_limit"), QStringLiteral("文件超过当前读取限额。"));
    }
    if (bytes.isEmpty()) {
        return failure(QStringLiteral("invalid_document"), QStringLiteral("文件为空。"));
    }

    PdfiumSession session;
    PdfHandle<FPDF_DOCUMENT, &FPDF_CloseDocument> document(
        FPDF_LoadMemDocument64(bytes.constData(), static_cast<size_t>(bytes.size()), nullptr),
        &FPDF_CloseDocument);
    if (!document) {
        const unsigned long error = FPDF_GetLastError();
        if (error == FPDF_ERR_PASSWORD || error == FPDF_ERR_SECURITY) {
            return failure(QStringLiteral("encrypted"),
                           QStringLiteral("加密或受保护 PDF 不在当前读取范围内。"));
        }
        return failure(QStringLiteral("invalid_document"),
                       QStringLiteral("PDF 无法解析，解析器错误码 %1。").arg(error));
    }
    if (FPDF_GetSecurityHandlerRevision(document.get()) >= 0) {
        return failure(QStringLiteral("encrypted"),
                       QStringLiteral("加密或受保护 PDF 不在当前读取范围内。"));
    }
    const int pageCount = FPDF_GetPageCount(document.get());
    if (pageCount <= 0) {
        return failure(QStringLiteral("invalid_document"), QStringLiteral("PDF 中没有可读页面。"));
    }
    if (pageCount > limits.pages) {
        return failure(QStringLiteral("page_limit"), QStringLiteral("页数超过当前读取限额。"));
    }

    PdfReadResult result;
    int totalCharacters = 0;
    int textPages = 0;
    bool hasUnmappedCharacters = false;
    for (int index = 0; index < pageCount; ++index) {
        PdfHandle<FPDF_PAGE, &FPDF_ClosePage> page(
            FPDF_LoadPage(document.get(), index), &FPDF_ClosePage);
        if (!page) {
            return failure(QStringLiteral("page_load"),
                           QStringLiteral("第 %1 页读取失败。").arg(index + 1));
        }
        PdfHandle<FPDF_TEXTPAGE, &FPDFText_ClosePage> textPage(
            FPDFText_LoadPage(page.get()), &FPDFText_ClosePage);
        if (!textPage) {
            return failure(QStringLiteral("text_load"),
                           QStringLiteral("第 %1 页文本读取失败。").arg(index + 1));
        }
        const int count = FPDFText_CountChars(textPage.get());
        if (count < 0) {
            return failure(QStringLiteral("text_load"), QStringLiteral("无法确定页面文本长度。"));
        }
        if (count > limits.charactersPerPage || count > limits.totalCharacters - totalCharacters) {
            return failure(QStringLiteral("text_limit"), QStringLiteral("文本长度超过当前读取限额。"));
        }
        totalCharacters += count;
        PdfTextPage extracted;
        extracted.number = index + 1;
        std::u32string unicode;
        unicode.reserve(static_cast<size_t>(count));
        for (int character = 0; character < count; ++character) {
            auto value = FPDFText_GetUnicode(textPage.get(), character);
            // ToUnicode 的补充平面映射可能返回两个代理项，也允许直接返回完整标量。
            if (value >= 0xd800 && value <= 0xdbff && character + 1 < count) {
                const auto low = FPDFText_GetUnicode(textPage.get(), character + 1);
                if (low >= 0xdc00 && low <= 0xdfff) {
                    value = 0x10000 + ((value - 0xd800) << 10) + (low - 0xdc00);
                    ++character;
                }
            }
            if (value == 0 || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
                unicode.push_back(U'\ufffd');
                ++extracted.unmappedCharacters;
            } else {
                unicode.push_back(static_cast<char32_t>(value));
            }
        }
        extracted.text = QString::fromUcs4(unicode.data(), static_cast<qsizetype>(unicode.size()));
        hasUnmappedCharacters = hasUnmappedCharacters || extracted.unmappedCharacters > 0;
        if (!extracted.text.trimmed().isEmpty()) {
            ++textPages;
        }
        result.pages.append(extracted);
    }
    result.status = hasUnmappedCharacters ? QStringLiteral("partial_text")
        : textPages == 0 ? QStringLiteral("no_text")
        : textPages < pageCount ? QStringLiteral("mixed_text") : QStringLiteral("text");
    result.message = textPages == 0
        ? QStringLiteral("未提取到可用文本，请人工整理；不能仅据此认定为扫描件。")
        : QStringLiteral("文本需逐页校正；阅读顺序、段落边界和不可映射字符均需人工核对。");
    return result;
}

} // 命名空间 sceneforge::documents
