#include "../src/media/contentcredentials.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QImage>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool value, const QString& message) { if (!value) throw std::runtime_error(message.toStdString()); }
void test()
{
    std::atomic_bool cancelled{false};
    const auto tool = QDir(QCoreApplication::applicationDirPath()).filePath("content-credentials/c2patool.exe");
    const auto sample = QStringLiteral(SCENEFORGE_CREDENTIAL_SAMPLE);
    auto result = inspectContentCredential(sample, {}, tool, cancelled);
    require(result.value("state") == "recognized", result.value("message").toString());
    require(result.value("signatureStatus") == "validated", "official fixture signature not validated");
    require(result.value("contentBindingStatus") == "matched", "official fixture content binding missing");
    require(result.value("certificateTrust") == "not_established", "test signer incorrectly trusted");
    require(!result.value("claims").toMap().isEmpty(), "claims missing");
    QTemporaryDir dir; QImage image(sample); require(!image.isNull(), "sample load failed");
    require(image.save(dir.filePath("reencoded.jpg")), "reencode failed");
    result = inspectContentCredential(dir.filePath("reencoded.jpg"), {}, tool, cancelled);
    require(result.value("state") != "recognized", "reencoded image claimed credentials retained");
    QFile original(sample); require(original.open(QIODevice::ReadOnly), "read fixture");
    auto bytes = original.readAll(); bytes[bytes.size() - 100] = char(bytes[bytes.size() - 100] ^ 1);
    QFile changed(dir.filePath("changed.jpg")); require(changed.open(QIODevice::WriteOnly) && changed.write(bytes) == bytes.size(), "write altered sample"); changed.close();
    result = inspectContentCredential(changed.fileName(), {}, tool, cancelled);
    require(result.value("contentBindingStatus") != "matched", "altered bytes accepted");
    cancelled.store(true); result = inspectContentCredential(sample, {}, tool, cancelled);
    require(result.value("state") != "recognized", "cancelled inspection succeeded");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    if (!QFileInfo::exists(QDir(QCoreApplication::applicationDirPath()).filePath("content-credentials/c2patool.exe"))) {
        std::cout << "SKIP: configure SCENEFORGE_C2PATOOL to verify credentials\n"; return 77;
    }
    try { test(); std::cout << "Content credential tests passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
