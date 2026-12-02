#include "docxreader.h"

#include <QSet>
#include <QXmlStreamReader>

namespace sceneforge::documents {
namespace {

const QString relationshipNamespace = QStringLiteral(
    "http://schemas.openxmlformats.org/package/2006/relationships");
const QString contentTypesNamespace = QStringLiteral(
    "http://schemas.openxmlformats.org/package/2006/content-types");

bool isWordNamespace(QStringView name)
{
    return name == QLatin1String("http://schemas.openxmlformats.org/wordprocessingml/2006/main")
        || name == QLatin1String("http://purl.oclc.org/ooxml/wordprocessingml/main");
}

DocxInspection failure(const QString& code)
{
    DocxInspection result;
    result.errorCode = code;
    return result;
}

QString validateXml(const QByteArray& bytes)
{
    QXmlStreamReader xml(bytes);
    xml.setEntityExpansionLimit(1024);
    int depth = 0;
    int tokens = 0;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.tokenType() == QXmlStreamReader::DTD) {
            return QStringLiteral("xml_dtd");
        }
        if (xml.isStartElement()) {
            ++depth;
        } else if (xml.isEndElement()) {
            --depth;
        }
        if (++tokens > 500000 || depth > 256) {
            return QStringLiteral("xml_limit");
        }
    }
    return xml.hasError() ? QStringLiteral("invalid_xml") : QString();
}

QString resolvePart(const QString& owner, const QString& target)
{
    // 原型仅接收普通包内路径；URI 编码或查询/片段需另做 OPC 兼容验证。
    if (target.isEmpty() || target.contains(QLatin1Char('\\'))
        || target.contains(QLatin1Char(':')) || target.contains(QLatin1Char('%'))
        || target.contains(QLatin1Char('?')) || target.contains(QLatin1Char('#'))) {
        return {};
    }
    QStringList segments;
    if (!target.startsWith(QLatin1Char('/'))) {
        const int slash = owner.lastIndexOf(QLatin1Char('/'));
        if (slash >= 0) {
            segments = owner.left(slash).split(QLatin1Char('/'));
        }
    }
    const QString relative = target.startsWith(QLatin1Char('/')) ? target.mid(1) : target;
    for (const auto& segment : relative.split(QLatin1Char('/'))) {
        if (segment.isEmpty()) {
            return {};
        }
        if (segment == QStringLiteral("..")) {
            if (segments.isEmpty()) {
                return {};
            }
            segments.removeLast();
        } else if (segment != QStringLiteral(".")) {
            segments.append(segment);
        }
    }
    return segments.join(QLatin1Char('/'));
}

QString ownerPart(const QString& relationships)
{
    if (relationships == QStringLiteral("_rels/.rels")) {
        return {};
    }
    const int marker = relationships.lastIndexOf(QStringLiteral("/_rels/"));
    if (marker >= 0) {
        return relationships.left(marker + 1) + relationships.mid(marker + 7).chopped(5);
    }
    if (relationships.startsWith(QStringLiteral("_rels/"))) {
        return relationships.mid(6).chopped(5);
    }
    return {};
}

void warn(DocxInspection& result, const QString& code)
{
    if (!result.warnings.contains(code)) {
        result.warnings.append(code);
    }
}

} // 匿名命名空间

DocxInspection inspectDocx(const QString& path, const ZipReadLimits& limits)
{
    const auto package = readBoundedZip(path, limits);
    if (!package.succeeded()) {
        return failure(package.errorCode);
    }
    if (!package.parts.contains(QStringLiteral("[Content_Types].xml"))
        || !package.parts.contains(QStringLiteral("_rels/.rels"))) {
        return failure(QStringLiteral("not_docx"));
    }
    for (auto part = package.parts.cbegin(); part != package.parts.cend(); ++part) {
        if (part.key().endsWith(QStringLiteral(".xml")) || part.key().endsWith(QStringLiteral(".rels"))) {
            const auto error = validateXml(part.value());
            if (!error.isEmpty()) {
                return failure(error);
            }
        }
    }

    DocxInspection result;
    result.partCount = static_cast<int>(package.parts.size());
    for (auto part = package.parts.cbegin(); part != package.parts.cend(); ++part) {
        if (!part.key().endsWith(QStringLiteral(".rels"))) {
            continue;
        }
        const bool root = part.key() == QStringLiteral("_rels/.rels");
        const auto owner = ownerPart(part.key());
        if (!root && (owner.isEmpty() || !package.parts.contains(owner))) {
            return failure(QStringLiteral("invalid_relationship"));
        }
        QXmlStreamReader xml(part.value());
        xml.readNextStartElement();
        if (xml.name() != QLatin1String("Relationships") || xml.namespaceUri() != relationshipNamespace) {
            return failure(QStringLiteral("invalid_relationship"));
        }
        QSet<QString> ids;
        while (xml.readNextStartElement()) {
            if (xml.name() != QLatin1String("Relationship") || xml.namespaceUri() != relationshipNamespace) {
                return failure(QStringLiteral("invalid_relationship"));
            }
            const auto attributes = xml.attributes();
            const auto id = attributes.value(QStringLiteral("Id")).toString();
            const auto type = attributes.value(QStringLiteral("Type")).toString();
            const auto target = attributes.value(QStringLiteral("Target")).toString();
            const auto mode = attributes.value(QStringLiteral("TargetMode")).toString();
            if (id.isEmpty() || ids.contains(id) || type.isEmpty() || target.isEmpty()
                || (!mode.isEmpty() && mode != QStringLiteral("Internal") && mode != QStringLiteral("External"))) {
                return failure(QStringLiteral("invalid_relationship"));
            }
            ids.insert(id);
            const bool main = type == QStringLiteral(
                "http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument")
                || type == QStringLiteral("http://purl.oclc.org/ooxml/officeDocument/relationships/officeDocument");
            if (mode == QStringLiteral("External")) {
                if (main) {
                    return failure(QStringLiteral("external_main_part"));
                }
                warn(result, QStringLiteral("external_relationship_not_fetched"));
            } else {
                const auto resolved = resolvePart(owner, target);
                if (resolved.isEmpty() || !package.parts.contains(resolved)) {
                    return failure(QStringLiteral("missing_or_unsafe_relationship"));
                }
                if (root && main) {
                    if (!result.mainPart.isEmpty()) {
                        return failure(QStringLiteral("ambiguous_main_part"));
                    }
                    result.mainPart = resolved;
                }
                if (type.endsWith(QStringLiteral("/header")) || type.endsWith(QStringLiteral("/footer"))) {
                    warn(result, QStringLiteral("header_footer_not_in_body"));
                } else if (type.endsWith(QStringLiteral("/image")) || type.endsWith(QStringLiteral("/oleObject"))
                           || type.endsWith(QStringLiteral("/aFChunk"))) {
                    warn(result, QStringLiteral("related_asset_not_converted"));
                }
            }
            xml.skipCurrentElement();
        }
    }
    if (result.mainPart.isEmpty()) {
        return failure(QStringLiteral("not_docx"));
    }
    // 主部件由 OPC 关系指定，名称不一定以 .xml 结尾；进入正文解析前必须同样校验。
    if (!result.mainPart.endsWith(QStringLiteral(".xml"))) {
        const auto error = validateXml(package.parts.value(result.mainPart));
        if (!error.isEmpty()) {
            return failure(error);
        }
    }

    QXmlStreamReader types(package.parts.value(QStringLiteral("[Content_Types].xml")));
    types.readNextStartElement();
    if (types.name() != QLatin1String("Types") || types.namespaceUri() != contentTypesNamespace) {
        return failure(QStringLiteral("invalid_content_types"));
    }
    QSet<QString> declaredParts;
    bool documentType = false;
    while (types.readNextStartElement()) {
        if (types.namespaceUri() != contentTypesNamespace) {
            return failure(QStringLiteral("invalid_content_types"));
        }
        if (types.name() == QLatin1String("Override")) {
            const auto name = types.attributes().value(QStringLiteral("PartName")).toString();
            const auto resolved = resolvePart({}, name);
            if (!name.startsWith(QLatin1Char('/')) || resolved.isEmpty() || declaredParts.contains(resolved)) {
                return failure(QStringLiteral("invalid_content_types"));
            }
            declaredParts.insert(resolved);
            if (resolved == result.mainPart) {
                documentType = types.attributes().value(QStringLiteral("ContentType")) == QLatin1String(
                    "application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml");
            }
        } else if (types.name() != QLatin1String("Default")) {
            return failure(QStringLiteral("invalid_content_types"));
        }
        types.skipCurrentElement();
    }
    if (!documentType) {
        return failure(QStringLiteral("unsupported_document_type"));
    }

    QXmlStreamReader document(package.parts.value(result.mainPart));
    document.readNextStartElement();
    if (document.name() != QLatin1String("document") || !isWordNamespace(document.namespaceUri())) {
        return failure(QStringLiteral("invalid_document_root"));
    }
    QList<int> paragraphs;
    int tableDepth = 0;
    int insertedDepth = 0;
    int deletedDepth = 0;
    int bodyCount = 0;
    const QSet<QString> knownElements{
        QStringLiteral("body"), QStringLiteral("p"), QStringLiteral("pPr"), QStringLiteral("pStyle"),
        QStringLiteral("r"), QStringLiteral("rPr"), QStringLiteral("rStyle"), QStringLiteral("t"),
        QStringLiteral("delText"), QStringLiteral("instrText"), QStringLiteral("ins"), QStringLiteral("del"),
        QStringLiteral("tbl"), QStringLiteral("tblPr"), QStringLiteral("tblGrid"), QStringLiteral("tblStyle"),
        QStringLiteral("tblW"), QStringLiteral("gridCol"), QStringLiteral("tr"), QStringLiteral("trPr"),
        QStringLiteral("tblHeader"), QStringLiteral("tc"), QStringLiteral("tcPr"), QStringLiteral("hyperlink"),
        QStringLiteral("sectPr"), QStringLiteral("headerReference"), QStringLiteral("footerReference"),
        QStringLiteral("pgSz"), QStringLiteral("pgMar"), QStringLiteral("cols"), QStringLiteral("tab"),
        QStringLiteral("br"), QStringLiteral("cr")};
    while (!document.atEnd()) {
        document.readNext();
        if (!isWordNamespace(document.namespaceUri())) {
            if (document.isStartElement()) {
                warn(result, QStringLiteral("extension_element:") + document.namespaceUri().toString()
                             + QLatin1Char(':') + document.name().toString());
            }
            continue;
        }
        const auto name = document.name();
        if (document.isEndElement()) {
            if (name == QLatin1String("p")) {
                paragraphs.removeLast();
            } else if (name == QLatin1String("tbl")) {
                --tableDepth;
            } else if (name == QLatin1String("ins")) {
                --insertedDepth;
            } else if (name == QLatin1String("del")) {
                --deletedDepth;
            }
            continue;
        }
        if (!document.isStartElement()) {
            continue;
        }
        if (!knownElements.contains(name.toString())) {
            warn(result, QStringLiteral("unhandled_word_element:") + name.toString());
        }
        if (name == QLatin1String("body")) {
            ++bodyCount;
        } else if (name == QLatin1String("p")) {
            if (!paragraphs.isEmpty()) {
                warn(result, QStringLiteral("nested_paragraph_requires_review"));
            }
            paragraphs.append(static_cast<int>(result.paragraphs.size()));
            result.paragraphs.append({{}, tableDepth > 0, {}});
        } else if (name == QLatin1String("tbl")) {
            ++tableDepth;
            warn(result, QStringLiteral("table_layout_requires_review"));
        } else if (name == QLatin1String("ins")) {
            ++insertedDepth;
            warn(result, QStringLiteral("revisions_not_accepted"));
        } else if (name == QLatin1String("del")) {
            ++deletedDepth;
            warn(result, QStringLiteral("revisions_not_accepted"));
        } else if (name == QLatin1String("cols")) {
            warn(result, QStringLiteral("columns_require_review"));
        } else if (name == QLatin1String("drawing") || name == QLatin1String("pict")
                   || name == QLatin1String("object") || name == QLatin1String("altChunk")) {
            warn(result, QStringLiteral("embedded_content_not_converted"));
        } else if (name == QLatin1String("pStyle") && !paragraphs.isEmpty()) {
            result.paragraphs[paragraphs.last()].styleId = document.attributes()
                .value(document.namespaceUri(), QStringLiteral("val")).toString();
        } else if (name == QLatin1String("t") || name == QLatin1String("delText")
                   || name == QLatin1String("instrText") || name == QLatin1String("tab")
                   || name == QLatin1String("br") || name == QLatin1String("cr")) {
            const QString kind = name == QLatin1String("instrText") ? QStringLiteral("field_instruction")
                : (deletedDepth > 0 || name == QLatin1String("delText")) ? QStringLiteral("deleted")
                : insertedDepth > 0 ? QStringLiteral("inserted") : QStringLiteral("normal");
            if (kind == QStringLiteral("field_instruction")) {
                warn(result, QStringLiteral("field_instruction_not_evaluated"));
            }
            const QString text = name == QLatin1String("tab") ? QStringLiteral("\t")
                : (name == QLatin1String("br") || name == QLatin1String("cr")) ? QStringLiteral("\n")
                : document.readElementText();
            if (paragraphs.isEmpty()) {
                return failure(QStringLiteral("text_outside_paragraph"));
            }
            result.paragraphs[paragraphs.last()].runs.append({text, kind});
        }
    }
    if (document.hasError()) {
        return failure(QStringLiteral("invalid_document_xml"));
    }
    if (bodyCount != 1) {
        return failure(QStringLiteral("invalid_document_body"));
    }
    warn(result, QStringLiteral("style_ids_are_not_script_roles"));
    warn(result, QStringLiteral("unhandled_parts_preserved_in_original"));
    return result;
}

} // 命名空间 sceneforge::documents
