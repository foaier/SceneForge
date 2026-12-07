#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QThread>
#include <cstdio>

// 协议故障夹具：只由测试复制并显式调用，不作为产品组件交付。
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); const auto mode = QFileInfo(app.applicationFilePath()).baseName();
    QFile output; if (!output.open(stdout, QIODevice::WriteOnly)) return 2;
    if (mode == "oversized") { output.write(QByteArray(40000, 'x')); output.flush(); return 0; }
    if (mode == "timeout") { QThread::sleep(10); return 0; }
    if (mode == "invalid") { output.write("not-json"); output.flush(); return 0; }
    if (app.arguments().size() != 2) return 2;
    if (mode == "lifetime") {
        QFile signal(QFileInfo(app.arguments().last()).dir().filePath("preview.pcm.part"));
        if (!signal.open(QIODevice::WriteOnly | QIODevice::NewOnly)
            || signal.write(QByteArray::number(app.applicationPid())) <= 0 || !signal.flush()) return 2;
        signal.close(); QThread::sleep(20); return 0;
    }
    QFile request(app.arguments().last()); if (!request.open(QIODevice::ReadOnly)) return 2;
    const auto bytes = request.readAll(); const auto json = QJsonDocument::fromJson(bytes).object();
    if (json.contains("firstFrame")) {
        const auto first = json["firstFrame"].toInteger(), count = json["endFrame"].toInteger() - first;
        const int width = json["displayWidth"].toInt(), height = json["displayHeight"].toInt();
        const qint64 frameBytes = qint64(width) * height * 8;
        if (frameBytes <= 0 || frameBytes > 1024 * 1024 || count <= 0 || count > 18) return 2;
        const QByteArray frame(frameBytes, '\0'), payload(frameBytes * count, '\0');
        QFile file(QFileInfo(request).dir().filePath("frames.rgba64"));
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(payload) != payload.size()) return 2;
        file.close(); QJsonArray hashes;
        for (int i = 0; i < count; ++i) hashes.append(QString::fromLatin1(QCryptographicHash::hash(frame, QCryptographicHash::Sha256).toHex()));
        QJsonObject receipt{{"firstFrame", first}, {"frameCount", count}, {"width", width}, {"height", height}, {"byteCount", payload.size()},
            {"requestSha256", QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())},
            {"sha256", QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex())},
            {"frameSha256", hashes}, {"pixelFormat", "rgba64le"}, {"colorSpace", "srgb-rec709-full"}};
        if (mode == "wrong-context") receipt["requestSha256"] = QString(64, '0');
        if (mode == "wrong-sha") receipt["sha256"] = QString(64, '0');
        if (mode == "wrong-frame-sha") { hashes[0] = QString(64, '0'); receipt["frameSha256"] = hashes; }
        if (mode == "wrong-range") receipt["firstFrame"] = first + 1;
        if (mode == "wrong-color") receipt["colorSpace"] = "unknown";
        if (mode == "fractional") receipt["frameCount"] = .5;
        if (mode == "truncated") { if (!file.open(QIODevice::WriteOnly) || !file.resize(3)) return 2; file.close(); }
        if (mode == "source-changed") {
            QFile source(json["snapshot"].toObject()["sources"].toArray()[0].toObject()["originalPath"].toString());
            if (!source.open(QIODevice::ReadWrite) || !source.seek(100)) return 2;
            const auto saved = source.read(1);
            if (saved.size() != 1 || !source.seek(100) || source.write(QByteArray(1, char(saved[0] ^ 1))) != 1) return 2;
        }
        output.write(QJsonDocument(QJsonObject{{"formatVersion", 1}, {"ok", true}, {"pictures", receipt}}).toJson(QJsonDocument::Compact));
        return output.flush() ? 0 : 2;
    }
    const auto first = json["firstSample"].toInteger(), count = json["endSample"].toInteger() - first;
    const auto payload = QByteArray(count * 4, '\0');
    QFile pcm(QFileInfo(request).dir().filePath("preview.pcm"));
    if (!pcm.open(QIODevice::WriteOnly | QIODevice::NewOnly) || pcm.write(payload) != payload.size()) return 2;
    pcm.close();
    if (mode == "source-changed") {
        QFile source(json["snapshot"].toObject()["sources"].toArray()[0].toObject()["originalPath"].toString());
        if (!source.open(QIODevice::ReadWrite) || !source.seek(100)) return 2;
        const auto saved = source.read(1);
        if (saved.size() != 1 || !source.seek(100) || source.write(QByteArray(1, char(saved[0] ^ 1))) != 1) return 2;
    }
    QJsonObject receipt{{"firstSample", first}, {"sampleCount", count}, {"byteCount", count * 4}, {"clippedSamples", 0}, {"peak", 0},
        {"requestSha256", QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())},
        {"sha256", QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex())}};
    if (mode == "wrong-context") receipt["requestSha256"] = QString(64, '0');
    if (mode == "wrong-sha") receipt["sha256"] = QString(64, '0');
    if (mode == "wrong-range") receipt["firstSample"] = first + 1;
    if (mode == "fractional") receipt["clippedSamples"] = .5;
    if (mode == "truncated") { if (!pcm.open(QIODevice::WriteOnly) || !pcm.resize(3)) return 2; pcm.close(); }
    output.write(QJsonDocument(QJsonObject{{"formatVersion", 1}, {"ok", true}, {"mix", receipt}}).toJson(QJsonDocument::Compact));
    return output.flush() ? 0 : 2;
}
