#include "../../src/documents/readers/fountainreader.h"
#include "../../src/documents/writers/fountainwriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::documents;
namespace {
void require(bool value, const QString& message)
{
    if (!value) throw std::runtime_error(message.toStdString());
}
void write(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), QStringLiteral("无法写入原型样例"));
}
QByteArray read(const QString& path)
{
    QFile file(path); require(file.open(QIODevice::ReadOnly), QStringLiteral("无法读回样例")); return file.readAll();
}
QVariantList adopted(const FountainReadResult& result)
{
    require(result.errorCode.isEmpty(), result.errorCode);
    QVariantList list;
    for (const auto& value : result.blocks) {
        const auto row = value.toMap();
        if (row.value("included").toBool()) list.append(QVariantMap{{"type", row.value("type")}, {"text", row.value("text")}});
    }
    return list;
}
void verify(const QString& fixture, const QString& directory)
{
    const auto sourceBefore = read(fixture);
    const auto result = readFountain(fixture);
    const auto rows = adopted(result);
    require(rows.size() == 9 && rows[0].toMap().value("type") == "scene_heading"
        && rows[2].toMap().value("type") == "character" && rows[4].toMap().value("type") == "dialogue",
        QStringLiteral("代表性 Fountain 的场景/动作/角色/对白识别错误"));
    require(result.blocks.size() == 14 && read(fixture) == sourceBefore, QStringLiteral("注释/大纲未保留或修改了原件"));
    ExportDocument document;
    document.title = QStringLiteral("末卷 The Last Reel"); document.author = QStringLiteral("SceneForge Author");
    document.templateId = QStringLiteral("plain");
    document.paragraphs = {{"title", document.title}, {"episode", "第一集"},
        {"scene_heading", "INT. ARCHIVE - NIGHT"}, {"action", "INT. MUST STAY ACTION\nMAYA MUST STAY ACTION"},
        {"character", "林舟"}, {"parenthetical", "(whispering)"}, {"dialogue", "Anchor01 我们一起看。\nAnchor02 The last reel."},
        {"transition", "CUT TO:"}, {"scene_heading", "EXT. STREET - DAY"},
        {"action", "Anchor03 原样 <标签> & 引号。字面 *星* _线_ 与 \\path。"}, {"character", "McCLANE"}, {"dialogue", "Anchor04 Goodbye."},
        {"transition", "转入回忆"}};
    const auto path = QDir(directory).filePath(QStringLiteral("roundtrip.fountain"));
    QString error;
    require(writeFountain(document, path, &error), error);
    const auto actual = adopted(readFountain(path));
    QVariantList expected;
    for (const auto& paragraph : document.paragraphs) {
        if (paragraph.kind == "title" || paragraph.kind == "episode") continue;
        expected.append(QVariantMap{{"type", paragraph.kind}, {"text", paragraph.text}});
    }
    require(actual == expected, QStringLiteral("本机 Fountain 往返语义或中英文正文不一致"));
    write(QDir(directory).filePath(QStringLiteral("expected.json")), QJsonDocument::fromVariant(expected).toJson());
    const auto before = read(path);
    require(!writeFountain(document, path, &error) && read(path) == before, QStringLiteral("覆盖了已有输出"));
    const auto boundary = QDir(directory).filePath(QStringLiteral("boundary.fountain"));
    write(boundary, QByteArray::fromHex("efbbbf") + QByteArray(".INT. ROOM - NIGHT\r\n\r\n@MAYA\r\nHello.\r\n\r\n[[private\r\n\r\nnote]]\r\n\r\n/* hidden\r\n\r\n@BOB\r\nsecret */\r\n"));
    const auto comments = readFountain(boundary);
    require(adopted(comments).size() == 3 && comments.blocks.size() == 5,
        QStringLiteral("BOM/CRLF 或跨行隐藏内容识别错误"));
    write(boundary, QByteArray("!Visible [[mixed private note]]\n\n/* unclosed\n\nINT. HIDDEN - NIGHT"));
    const auto unclosed = readFountain(boundary);
    require(adopted(unclosed).isEmpty() && unclosed.blocks.size() == 2
        && unclosed.warnings.contains(QStringLiteral("fountain_unclosed_comment")), QStringLiteral("未闭合注释泄露或未提示"));
    write(boundary, QByteArray("@MAYA ^\nHello.\n\n~lyrics\n\n> CENTERED <\n\n!literal \\*star\\* and \\_line\\_"));
    const auto unsupported = readFountain(boundary);
    require(adopted(unsupported).size() == 5 && unsupported.blocks.first().toMap().value("notice").toString().contains(QStringLiteral("双人对白"))
        && unsupported.blocks.last().toMap().value("text").toString() == QStringLiteral("literal *star* and _line_"),
        QStringLiteral("未支持结构的提示或转义文字丢失"));
    write(boundary, QByteArray("bad\xff", 4));
    require(readFountain(boundary).errorCode == "fountain_invalid_utf8", QStringLiteral("无效 UTF-8 被替换后接受"));
    write(boundary, QByteArray("bad\0text", 8));
    require(!readFountain(boundary).errorCode.isEmpty(), QStringLiteral("接受了控制字符"));
    write(boundary, QByteArray("!a\n\n").repeated(5001));
    const auto limit = readFountain(boundary);
    require(limit.errorCode.contains("limit") && limit.blocks.isEmpty(), QStringLiteral("超限返回部分成功"));
    document.paragraphs.append(ExportParagraph{"action", "PRIVATE [[must not be hidden]]"});
    require(!formatFountain(document).error.isEmpty(), QStringLiteral("允许隐式隐藏输出正文"));
    document.paragraphs.last() = {"voice_over", "旁白正文"};
    require(formatFountain(document).warnings.size() >= 2 && formatFountain(document).text.contains(QStringLiteral("画外音：旁白正文")),
        QStringLiteral("类型降级未提示或丢失文字"));
    std::cout << "Fountain 结构往返、中英文、注释/删稿、损失提示、边界和原件保护通过。\n";
}
}
int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    try {
        require(app.arguments().size() == 3, QStringLiteral("需要输入样例与输出根目录"));
        require(QDir().mkpath(app.arguments()[2]), QStringLiteral("无法建立样例根目录"));
        QTemporaryDir directory(QDir(app.arguments()[2]).filePath(QStringLiteral("run-XXXXXX")));
        require(directory.isValid(), QStringLiteral("无法建立独立输出目录")); directory.setAutoRemove(false);
        verify(app.arguments()[1], directory.path());
        std::cout << directory.path().toStdString() << '\n';
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
