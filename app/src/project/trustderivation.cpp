#include "trustderivation.h"
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>

namespace sceneforge::project {
bool preserveTrustDerivation(const QString& source, const QString& destination, const QString& sha256, QString* error)
{
    const QFileInfo input(source);
    const auto sidecar = input.dir().filePath(input.completeBaseName() + ".sceneforge.json");
    if (!QFileInfo::exists(sidecar)) return true;
    QFile file(sidecar);
    if (QFileInfo(sidecar).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
        if (error) *error = QStringLiteral("来源旁车无法读取或超出 1 MiB；请核对后重新导入。"); return false;
    }
    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject() || document.object().value("outputSha256") != sha256) {
        if (error) *error = QStringLiteral("同名来源旁车与所选文件摘要不符；请核对来源后重新导入。"); return false;
    }
    const auto manifest = document.object(); QJsonArray sources;
    if (manifest.contains("sourceAssetId")) sources.append(QJsonObject{{"id", manifest.value("sourceAssetId")}, {"sha256", manifest.value("sourceSha256")}});
    for (const auto& value : manifest.value("sources").toArray()) {
        const auto row = value.toObject();
        sources.append(QJsonObject{{"id", row.value("assetId")}, {"sha256", row.value("sourceSha256")}});
    }
    if (sources.size() > 256) { if (error) *error = QStringLiteral("衍生来源数量超过 256 项，未丢弃来源静默导入。"); return false; }
    const auto bytes = QJsonDocument(QJsonObject{{"outputSha256", sha256}, {"sources", sources},
        {"informationType", "unsigned_sidecar_with_matching_output_hash"}}).toJson(QJsonDocument::Compact);
    // 与事务内读取上限一致，避免先导入文件、保存作品时才发现旁车过大。
    if (bytes.size() > 65536) {
        if (error) *error = QStringLiteral("衍生来源记录超过 64 KiB，未导入文件；请核对旁车内容。"); return false;
    }
    QSaveFile saved(destination + ".source.json");
    if (!saved.open(QIODevice::WriteOnly) || saved.write(bytes) != bytes.size() || !saved.commit()) {
        if (error) *error = QStringLiteral("无法保存衍生来源关联。"); return false;
    }
    return true;
}
}
