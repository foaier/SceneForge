#include "boundedzipreader.h"

#include <QFile>
#include <QSet>
#include <QStringList>

#include <zip.h>

#include <array>
#include <memory>

namespace sceneforge::documents {
namespace {

ZipReadResult failure(const char* code)
{
    // 任何成员读取失败均丢弃本轮候选，不能让调用方误用不完整的容器。
    return {QString::fromLatin1(code), {}};
}

bool isSafePartName(const QString& name)
{
    if (name.isEmpty() || name.startsWith(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
        || name.contains(QLatin1Char(':')) || name.contains(QLatin1Char('%'))
        || name.contains(QLatin1Char('?')) || name.contains(QLatin1Char('#'))) {
        return false;
    }
    for (const auto character : name) {
        if (character.unicode() < 32 || character == QChar::ReplacementCharacter) {
            return false;
        }
    }
    auto segments = name.split(QLatin1Char('/'));
    if (segments.last().isEmpty()) {
        segments.removeLast();
    }
    for (const auto& segment : segments) {
        if (segment.isEmpty() || segment == QStringLiteral(".") || segment == QStringLiteral("..")) {
            return false;
        }
    }
    return !segments.isEmpty();
}

} // 匿名命名空间

ZipReadResult readBoundedZip(const QString& path, const ZipReadLimits& limits)
{
    if (limits.archiveBytes <= 0 || limits.entryBytes <= 0 || limits.totalBytes <= 0
        || limits.entries <= 0 || limits.expansionRatio <= 0) {
        return failure("invalid_limits");
    }
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) {
        return failure("io");
    }
    if (input.size() > limits.archiveBytes) {
        return failure("archive_limit");
    }
    const auto bytes = input.read(limits.archiveBytes);
    if (input.error() != QFileDevice::NoError) {
        return failure("io");
    }
    if (!input.atEnd()) {
        return failure("archive_limit");
    }
    // 内存源避免 Windows 中文路径被第三方库按窄字符编码解释。
    zip_source_t* source = zip_source_buffer_create(bytes.constData(),
                                                   static_cast<zip_uint64_t>(bytes.size()), 0, nullptr);
    if (source == nullptr) {
        return failure("invalid_archive");
    }
    std::unique_ptr<zip_t, decltype(&zip_discard)> archive(
        zip_open_from_source(source, ZIP_RDONLY | ZIP_CHECKCONS, nullptr), &zip_discard);
    if (!archive) {
        zip_source_free(source);
        return failure("invalid_archive");
    }
    const auto count = zip_get_num_entries(archive.get(), 0);
    if (count < 0) {
        return failure("invalid_archive");
    }
    if (count > limits.entries) {
        return failure("entry_count_limit");
    }

    QSet<QString> names;
    zip_uint64_t declaredTotal = 0;
    // 先校验整个目录，再开始解压，未使用的成员也必须经过限额与名称检查。
    for (zip_uint64_t index = 0; index < static_cast<zip_uint64_t>(count); ++index) {
        zip_stat_t entry;
        zip_stat_init(&entry);
        const auto required = ZIP_STAT_NAME | ZIP_STAT_SIZE | ZIP_STAT_COMP_SIZE
                              | ZIP_STAT_COMP_METHOD | ZIP_STAT_ENCRYPTION_METHOD;
        if (zip_stat_index(archive.get(), index, 0, &entry) != 0
            || (entry.valid & required) != required) {
            return failure("invalid_entry");
        }
        const auto name = QString::fromUtf8(entry.name);
        if (!isSafePartName(name)) {
            return failure("unsafe_name");
        }
        const auto key = name.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (names.contains(key)) {
            return failure("duplicate_entry");
        }
        names.insert(key);
        zip_uint8_t operatingSystem = 0;
        zip_uint32_t attributes = 0;
        if (zip_file_get_external_attributes(archive.get(), index, 0, &operatingSystem, &attributes) != 0) {
            return failure("invalid_entry");
        }
        if (operatingSystem == ZIP_OPSYS_UNIX && ((attributes >> 16) & 0170000) == 0120000) {
            return failure("symbolic_link");
        }
        if (entry.encryption_method != ZIP_EM_NONE) {
            return failure("encrypted");
        }
        if (entry.comp_method != ZIP_CM_STORE && entry.comp_method != ZIP_CM_DEFLATE) {
            return failure("unsupported_compression");
        }
        if (entry.size > static_cast<zip_uint64_t>(limits.entryBytes)
            || entry.size > static_cast<zip_uint64_t>(limits.totalBytes) - declaredTotal) {
            return failure("expanded_size_limit");
        }
        declaredTotal += entry.size;
        if (entry.size > 0 && (entry.comp_size == 0
            || (entry.size - 1) / entry.comp_size >= static_cast<zip_uint64_t>(limits.expansionRatio))) {
            return failure("expansion_ratio_limit");
        }
    }

    ZipReadResult result;
    qint64 actualTotal = 0;
    for (zip_uint64_t index = 0; index < static_cast<zip_uint64_t>(count); ++index) {
        zip_stat_t entry;
        zip_stat_init(&entry);
        if (zip_stat_index(archive.get(), index, 0, &entry) != 0) {
            return failure("invalid_entry");
        }
        std::unique_ptr<zip_file_t, decltype(&zip_fclose)> member(
            zip_fopen_index(archive.get(), index, 0), &zip_fclose);
        if (!member) {
            return failure("entry_integrity");
        }
        QByteArray data;
        std::array<char, 8192> buffer{};
        for (;;) {
            const auto length = zip_fread(member.get(), buffer.data(), buffer.size());
            if (length < 0) {
                return failure("entry_integrity");
            }
            if (length == 0) {
                break;
            }
            if (length > limits.entryBytes - data.size() || length > limits.totalBytes - actualTotal) {
                return failure("expanded_size_limit");
            }
            actualTotal += length;
            data.append(buffer.data(), static_cast<qsizetype>(length));
        }
        if (zip_fclose(member.release()) != 0 || static_cast<zip_uint64_t>(data.size()) != entry.size) {
            return failure("entry_integrity");
        }
        const auto name = QString::fromUtf8(entry.name);
        if (name.endsWith(QLatin1Char('/'))) {
            if (!data.isEmpty()) {
                return failure("invalid_entry");
            }
        } else {
            result.parts.insert(name, data);
        }
    }
    return result;
}

} // 命名空间 sceneforge::documents
