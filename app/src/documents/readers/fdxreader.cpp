#include "fdxreader.h"

#include <QFile>
#include <QMap>
#include <QXmlStreamReader>

namespace sceneforge::documents {
namespace {
struct Node {
    QString name;
    QMap<QString, QString> attributes;
    QString text;
    QList<int> children;
    qint64 line = 0;
};

class Parser {
public:
    QList<Node> nodes;
    FdxReadResult result;

    bool read(const QByteArray& bytes)
    {
        QXmlStreamReader xml(bytes);
        QList<int> stack;
        qsizetype characters = 0;
        while (!xml.atEnd()) {
            const auto token = xml.readNext();
            if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) {
                result.errorCode = QStringLiteral("fdx_dtd_or_entity"); return false;
            }
            if (token == QXmlStreamReader::StartElement) {
                if (!xml.namespaceUri().isEmpty()) { result.errorCode = QStringLiteral("fdx_namespace"); return false; }
                if (stack.size() >= 64 || nodes.size() >= 100000) { result.errorCode = QStringLiteral("fdx_structure_limit"); return false; }
                Node node;
                node.name = xml.name().toString();
                node.line = xml.lineNumber();
                for (const auto& attribute : xml.attributes()) {
                    if (!attribute.namespaceUri().isEmpty()) { result.errorCode = QStringLiteral("fdx_namespace"); return false; }
                    node.attributes.insert(attribute.name().toString(), attribute.value().toString());
                }
                const auto index = static_cast<int>(nodes.size());
                nodes.append(node);
                if (!stack.isEmpty()) nodes[stack.last()].children.append(index);
                stack.append(index);
            } else if (token == QXmlStreamReader::EndElement) {
                if (!stack.isEmpty()) stack.removeLast();
            } else if (token == QXmlStreamReader::Characters && !stack.isEmpty()) {
                characters += xml.text().size();
                if (characters > 4000000) { result.errorCode = QStringLiteral("fdx_text_limit"); return false; }
                nodes[stack.last()].text += xml.text();
            }
        }
        if (xml.hasError() || nodes.isEmpty()) { result.errorCode = QStringLiteral("fdx_invalid_xml"); return false; }
        const auto& root = nodes.first();
        if (root.name != QStringLiteral("FinalDraft") || root.attributes.value("DocumentType") != QStringLiteral("Script")
            || !QStringList{"1", "2", "3", "5"}.contains(root.attributes.value("Version"))) {
            result.errorCode = QStringLiteral("fdx_unsupported_root_or_version"); return false;
        }
        return true;
    }

    QString allText(int index) const
    {
        const auto& node = nodes[index];
        // 不把 XML 缩进当作正文；Text 内的空白仍原样保留。
        QString text = node.name == QStringLiteral("Text") || !node.text.trimmed().isEmpty() ? node.text : QString();
        for (const auto child : node.children) {
            const auto value = allText(child);
            if (!text.isEmpty() && !value.isEmpty()) text += QLatin1Char('\n');
            text += value;
        }
        return text;
    }

    QString description(int index) const
    {
        const auto& node = nodes[index];
        QStringList attributes;
        for (auto it = node.attributes.cbegin(); it != node.attributes.cend(); ++it)
            attributes.append(it.key() + QStringLiteral("=") + it.value().left(100));
        return node.name + (attributes.isEmpty() ? QString() : QStringLiteral(" [") + attributes.join(QStringLiteral(", ")) + QLatin1Char(']'));
    }

    void add(int index, const QString& type, QString text, bool included, const QString& notice)
    {
        if (!result.errorCode.isEmpty()) return;
        if (result.blocks.size() >= 5000 || text.size() > 1000000) {
            result.errorCode = QStringLiteral("fdx_preview_limit"); return;
        }
        const auto original = text;
        text.replace(QChar::LineSeparator, QLatin1Char('\n'));
        result.blocks.append(QVariantMap{{"type", type}, {"text", text}, {"original", original},
            {"location", QStringLiteral("第 %1 行 · %2").arg(nodes[index].line).arg(description(index))},
            {"notice", notice}, {"included", included}, {"special", !notice.isEmpty()}});
    }

    void extra(int index, const QString& reason)
    {
        const auto text = allText(index);
        QStringList structures;
        QList<int> pending{index};
        int count = 0;
        while (!pending.isEmpty() && count < 64) {
            const auto current = pending.takeFirst();
            structures.append(description(current));
            pending.append(nodes[current].children);
            ++count;
        }
        if (!pending.isEmpty()) structures.append(QStringLiteral("更多子节点见原件"));
        add(index, QStringLiteral("unstructured_text"), text, false,
            reason + QStringLiteral("：") + structures.join(QStringLiteral(" / "))
                + QStringLiteral("；文字供核对，完整结构仅保留在原件，不自动写回导出"));
    }

    void paragraph(int index, bool dual)
    {
        const auto& node = nodes[index];
        // 段落中的裸文字不符合已验证结构，保留整段供人工整理，避免静默丢失。
        if (!node.text.trimmed().isEmpty()) {
            extra(index, QStringLiteral("段落含 Text 之外的文字，顺序需核对，默认排除"));
            return;
        }
        static const QMap<QString, QString> types = {{"Scene Heading", "scene_heading"}, {"Action", "action"},
            {"Character", "character"}, {"Dialogue", "dialogue"}, {"Parenthetical", "parenthetical"}, {"Transition", "transition"}};
        const auto kind = types.value(node.attributes.value("Type"));
        QString text;
        QStringList notices;
        bool hasText = false;
        bool hasDual = false;
        bool uncertainText = false;
        for (const auto child : node.children) {
            if (nodes[child].name == QStringLiteral("DualDialogue")) hasDual = true;
            if (nodes[child].name != QStringLiteral("Text")) continue;
            hasText = true;
            text += allText(child);
            if (!nodes[child].attributes.isEmpty()) notices.append(QStringLiteral("文本样式/修订属性不转换：") + description(child));
            if (!nodes[child].children.isEmpty()) {
                uncertainText = true;
                notices.append(QStringLiteral("Text 内嵌结构顺序不确定，默认排除并保留待整理文字：") + description(child));
            }
        }
        for (auto it = node.attributes.cbegin(); it != node.attributes.cend(); ++it) {
            if (it.key() != QStringLiteral("Type") && it.key() != QStringLiteral("Number"))
                notices.append(QStringLiteral("段落属性仅保留在原件：%1=%2").arg(it.key(), it.value().left(100)));
        }
        if (node.attributes.contains("Number")) {
            notices.append(QStringLiteral("原场号 %1 保留在来源属性中，不自动修改标题或建立独立编号字段")
                .arg(node.attributes.value("Number").left(100)));
        }
        if (dual) notices.append(QStringLiteral("双人对白按文件顺序展开，同步关系仅保留在原件"));
        if (kind.isEmpty()) notices.append(QStringLiteral("未知/不支持的段落类型，默认排除，请人工校正"));
        if (hasText || !hasDual) add(index, kind.isEmpty() ? QStringLiteral("unstructured_text") : kind, text,
            !kind.isEmpty() && !uncertainText, notices.join(QStringLiteral("；")));
        for (const auto child : node.children) {
            if (nodes[child].name == QStringLiteral("Text")) continue;
            if (nodes[child].name == QStringLiteral("DualDialogue")) body(child, true);
            else extra(child, QStringLiteral("未转换的段落扩展（默认排除）"));
        }
    }

    void body(int index, bool dual = false)
    {
        if (!nodes[index].text.trimmed().isEmpty())
            add(index, QStringLiteral("unstructured_text"), nodes[index].text, false,
                QStringLiteral("正文容器中存在未包裹的文字，默认排除，请校正"));
        for (const auto child : nodes[index].children) {
            if (!result.errorCode.isEmpty()) return;
            if (nodes[child].name == QStringLiteral("Paragraph")) paragraph(child, dual);
            else if (nodes[child].name == QStringLiteral("DualDialogue")) body(child, true);
            else extra(child, QStringLiteral("未识别的正文容器（默认排除）"));
        }
    }
};
}

FdxReadResult readFdx(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {{}, {}, QStringLiteral("fdx_unreadable")};
    if (file.size() > 8 * 1024 * 1024) return {{}, {}, QStringLiteral("fdx_size_limit")};
    const auto bytes = file.read(8 * 1024 * 1024);
    if (file.error() != QFileDevice::NoError || !file.atEnd()) return {{}, {}, QStringLiteral("fdx_unreadable")};
    Parser parser;
    if (!parser.read(bytes)) return {{}, {}, parser.result.errorCode};
    if (!parser.nodes.first().text.trimmed().isEmpty())
        parser.add(0, QStringLiteral("unstructured_text"), parser.nodes.first().text, false,
            QStringLiteral("根节点含正文容器之外的文字，默认排除，请核对原件"));
    int contents = 0;
    for (const auto child : parser.nodes.first().children) {
        if (parser.nodes[child].name == QStringLiteral("Content")) { ++contents; parser.body(child); }
        else parser.extra(child, QStringLiteral("标题页、设置或其他根节点，未纳入正文"));
    }
    if (contents != 1) parser.result.errorCode = QStringLiteral("fdx_ambiguous_content");
    if (!parser.result.errorCode.isEmpty()) return {{}, {}, parser.result.errorCode};
    parser.result.warnings.append(QStringLiteral("fdx_subset"));
    return parser.result;
}

} // 命名空间 sceneforge::documents
