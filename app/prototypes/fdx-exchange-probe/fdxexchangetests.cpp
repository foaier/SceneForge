#include "../../src/documents/readers/fdxreader.h"
#include "../../src/documents/writers/fdxwriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::documents;
namespace {
void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}
QByteArray bytes(const QString& path)
{
    QFile file(path); require(file.open(QIODevice::ReadOnly), QStringLiteral("无法读取验证文件")); return file.readAll();
}
void write(const QString& path, const QByteArray& value)
{
    QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(value) == value.size(), QStringLiteral("无法写入验证文件"));
}
QVariantList included(const FdxReadResult& result)
{
    require(result.errorCode.isEmpty(), result.errorCode);
    QVariantList rows;
    for (const auto& value : result.blocks) {
        const auto row = value.toMap();
        if (row.value("included").toBool()) rows.append(QVariantMap{{"type", row.value("type")}, {"text", row.value("text")}});
    }
    return rows;
}
void verify(const QString& fixture, const QString& directory)
{
    const auto original = bytes(fixture);
    const auto parsed = readFdx(fixture);
    const auto rows = included(parsed);
    require(rows.size() == 12, QStringLiteral("扩展样例正文数量或双人对白丢失"));
    const auto json = QJsonDocument::fromVariant(rows).toJson();
    require(json.contains("Then press play.") && json.contains("We watch it together.")
        && !json.contains("Maya finds the final reel.") && !json.contains("SceneForge sample"),
        QStringLiteral("摘要/标题页混入正文或双人对白丢失"));
    require(QJsonDocument::fromVariant(parsed.blocks).toJson().contains("SceneArcBeats"),
        QStringLiteral("未列明场景弧线扩展的转换损失"));
    require(parsed.blocks.size() == 17 && bytes(fixture) == original, QStringLiteral("未保留扩展审核项或原件变化"));
    ExportDocument document;
    document.title = QStringLiteral("末卷 The Last Reel"); document.author = QStringLiteral("测试作者 Author"); document.templateId = "plain";
    document.paragraphs = {{"title", document.title}, {"scene_heading", "INT. ARCHIVE - NIGHT"},
        {"action", "Anchor01 光线照亮 <标签> & \"文字\"。\n第二行。"}, {"character", "林舟 MAYA"},
        {"parenthetical", "(whispering)"}, {"dialogue", "Anchor02 我们一起看。"},
        {"transition", "CUT TO:"}, {"scene_heading", "EXT. STREET - DAY"}, {"character", "LEO"},
        {"dialogue", "Anchor03 Press play."}, {"action", "Anchor04 The end."}};
    const auto output = QDir(directory).filePath(QStringLiteral("roundtrip.fdx"));
    QString error;
    require(writeFdx(document, output, &error), error);
    QVariantList expected;
    for (const auto& row : document.paragraphs) {
        if (row.kind == "title") continue;
        expected.append(QVariantMap{{"type", row.kind}, {"text", row.text}});
    }
    require(included(readFdx(output)) == expected, QStringLiteral("基础语义/中英文/XML 特殊字符往返不一致"));
    write(QDir(directory).filePath(QStringLiteral("expected.json")), QJsonDocument::fromVariant(expected).toJson());
    const auto before = bytes(output);
    require(!writeFdx(document, output, &error) && bytes(output) == before, QStringLiteral("覆盖了已有输出"));
    const auto boundary = QDir(directory).filePath(QStringLiteral("boundary.fdx"));
    const QByteArray start("<FinalDraft DocumentType=\"Script\" Version=\"3\"><Content>");
    const QByteArray end("</Content></FinalDraft>");
    write(boundary, start + "<Paragraph Type=\"Action\"><Text Style=\"Bold\">Body</Text><ScriptNote><Paragraph><Text>PRIVATE_NOTE</Text></Paragraph></ScriptNote></Paragraph><Paragraph Type=\"FutureType\"><Text>UNKNOWN_TEXT</Text></Paragraph>" + end);
    const auto notes = readFdx(boundary);
    require(included(notes).size() == 1 && notes.blocks.size() == 3
        && !notes.blocks[1].toMap().value("included").toBool() && !notes.blocks[2].toMap().value("included").toBool()
        && !notes.blocks[0].toMap().value("notice").toString().isEmpty(), QStringLiteral("备注/未知类型默认采用或未列出样式损失"));
    write(boundary, start + "<Paragraph Type='Dialogue'><Text>Part &amp; </Text><Text>two&#x2028;three</Text></Paragraph>" + end);
    const auto splitText = included(readFdx(boundary));
    require(splitText.size() == 1 && splitText.first().toMap().value("text").toString() == QStringLiteral("Part & two\nthree"),
        QStringLiteral("多 Text 节点或行分隔符破坏正文"));
    write(boundary, start + "<Paragraph Type='Action'><Text>before<Future>inside</Future>after</Text></Paragraph>"
        "<Paragraph Type='Action'>bare<Text>wrapped</Text></Paragraph>loose" + end);
    const auto mixed = readFdx(boundary);
    const auto mixedJson = QJsonDocument::fromVariant(mixed.blocks).toJson();
    require(included(mixed).isEmpty() && mixed.blocks.size() == 3 && mixedJson.contains("before")
        && mixedJson.contains("inside") && mixedJson.contains("after") && mixedJson.contains("bare")
        && mixedJson.contains("wrapped") && mixedJson.contains("loose"),
        QStringLiteral("未知混合结构被自动采用或待整理文字丢失"));
    write(boundary, "<FinalDraft DocumentType='Script' Version='3'>root_text<Content/></FinalDraft>");
    const auto rootText = readFdx(boundary);
    require(included(rootText).isEmpty() && rootText.blocks.size() == 1
        && rootText.blocks.first().toMap().value("text").toString() == QStringLiteral("root_text"),
        QStringLiteral("根节点裸文字未保留供核对"));
    for (const auto& invalid : QList<QByteArray>{
            "<!DOCTYPE FinalDraft [<!ENTITY x 'secret'>]>" + start + "<Paragraph><Text>&x;</Text></Paragraph>" + end,
            start + "<Paragraph><Text>broken" + end,
            start + "</Content><Content>" + end,
            QByteArray("<FinalDraft xmlns='urn:unknown' DocumentType='Script' Version='3'><Content/></FinalDraft>"),
            QByteArray("<FinalDraft DocumentType='Script' Version='999'><Content/></FinalDraft>"),
            start + QByteArray("<Nested>").repeated(65) + QByteArray("</Nested>").repeated(65) + end,
            start + QByteArray("<Paragraph Type='Action'><Text>a</Text></Paragraph>").repeated(5001) + end}) {
        write(boundary, invalid);
        const auto failure = readFdx(boundary);
        require(!failure.errorCode.isEmpty() && failure.blocks.isEmpty(), QStringLiteral("异常 XML 返回部分成功"));
    }
    document.paragraphs.append(ExportParagraph{"voice_over", QStringLiteral("旁白内容")});
    const auto converted = formatFdx(document);
    require(converted.error.isEmpty() && converted.warnings.size() == 1
        && converted.preview.contains(QStringLiteral("画外音：旁白内容")), QStringLiteral("输出降级缺少说明"));
    std::cout << "FDX 基础语义、双人对白、扩展/备注、限额与异常 XML、原件及输出保护通过。\n";
}
}
int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    try {
        if (app.arguments().size() == 4 && app.arguments()[1] == "--convert") {
            const auto result = readFdx(app.arguments()[2]);
            require(result.errorCode.isEmpty(), result.errorCode);
            ExportDocument document;
            document.title = QStringLiteral("Interop");
            document.templateId = QStringLiteral("plain");
            for (const auto& value : included(result)) {
                const auto row = value.toMap();
                document.paragraphs.append({row.value("type").toString(), row.value("text").toString()});
            }
            QString error;
            require(writeFdx(document, app.arguments()[3], &error), error);
            std::cout << QJsonDocument::fromVariant(QVariantMap{{"blocks", result.blocks}, {"warnings", result.warnings}}).toJson().constData();
            return 0;
        }
        if (app.arguments().size() == 2) {
            const auto result = readFdx(app.arguments()[1]);
            require(result.errorCode.isEmpty(), result.errorCode);
            std::cout << QJsonDocument::fromVariant(included(result)).toJson().constData(); return 0;
        }
        require(app.arguments().size() == 3 && QDir().mkpath(app.arguments()[2]), QStringLiteral("需要样例和输出目录"));
        QTemporaryDir directory(QDir(app.arguments()[2]).filePath(QStringLiteral("run-XXXXXX")));
        require(directory.isValid(), QStringLiteral("无法创建独立目录")); directory.setAutoRemove(false);
        verify(app.arguments()[1], directory.path());
        std::cout << directory.path().toStdString() << '\n'; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
