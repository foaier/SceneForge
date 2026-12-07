#include "proxycatalog.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QHash>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::probe {
namespace {
void check(bool condition, const QString& error)
{ if (!condition) throw std::runtime_error(error.toStdString()); }
void running(const std::atomic_bool* cancelled)
{ check(!cancelled || !cancelled->load(), QStringLiteral("代理来源核验已取消")); }
QString uuid(const QJsonObject& object, const char* key)
{
    const auto value = object.value(QLatin1String(key));
    const auto parsed = QUuid::fromString(value.toString());
    check(value.isString() && !parsed.isNull() && parsed.toString(QUuid::WithoutBraces) == value.toString(), QStringLiteral("代理清单身份无效"));
    return value.toString();
}
QString digestValue(const QJsonObject& object, const char* key)
{
    const auto value = object.value(QLatin1String(key)).toString();
    check(value.size() == 64 && std::all_of(value.cbegin(), value.cend(), [](QChar c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    }), QStringLiteral("代理清单摘要无效"));
    return value;
}
QByteArray readManifest(const QString& path)
{
    QFile file(path);
    check(file.open(QIODevice::ReadOnly) && file.size() > 0 && file.size() <= 262144,
          QStringLiteral("代理关联清单缺失、不可读或过大"));
    const auto data = file.readAll();
    check(file.error() == QFileDevice::NoError && data.size() == file.size(), QStringLiteral("代理关联清单读取不完整"));
    return data;
}
ProxyFileIdentity decodeFile(const QJsonObject& object, int width, int height)
{
    ProxyFileIdentity file{object.value("name").toString(), digestValue(object, "sha256"), object.value("bytes").toInteger(-1),
                           object.value("color").toObject()};
    // 原型仅接受清单同目录的普通文件；不允许绝对路径、子目录、流名或目录链接绕行。
    check(object.size() == 6 && file.color.size() == 4 && file.color.value("range") == "tv" && file.color.value("matrix") == "bt709"
        && QStringList{"bt709", "unknown"}.contains(file.color.value("primaries").toString())
        && QStringList{"bt709", "unknown"}.contains(file.color.value("transfer").toString())
        && !file.name.isEmpty() && file.name != "." && file.name != ".."
        && !file.name.contains('/') && !file.name.contains('\\') && !file.name.contains(':')
        && !file.name.endsWith(' ') && !file.name.endsWith('.') && file.bytes > 0 && file.bytes <= 64LL * 1024 * 1024
        && object.value("bytes").toDouble(-1) == static_cast<double>(file.bytes)
        && object.value("width").toInt(-1) == width && object.value("height").toInt(-1) == height,
        QStringLiteral("代理文件登记或尺寸超出本原型范围"));
    return file;
}
void verifyFile(const QString& path, const ProxyFileIdentity& identity, const std::atomic_bool* cancelled, QFile* output = nullptr)
{
    running(cancelled);
    QFile file(path);
    check(file.open(QIODevice::ReadOnly) && file.size() == identity.bytes, QStringLiteral("代理/原件缺失或长度变化：") + identity.name);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 count = 0;
    while (count < identity.bytes) {
        running(cancelled);
        const auto data = file.read(std::min<qint64>(1024 * 1024, identity.bytes - count));
        check(!data.isEmpty(), QStringLiteral("代理/原件读取不完整：") + identity.name);
        hash.addData(data); count += data.size();
        if (output) check(output->write(data) == data.size(), QStringLiteral("代理预览副本写入失败"));
    }
    check(file.error() == QFileDevice::NoError && file.atEnd() && file.size() == identity.bytes
          && hash.result().toHex() == identity.sha256.toLatin1(), QStringLiteral("代理/原件摘要已变化：") + identity.name);
}
}

std::shared_ptr<const ProxyCatalog> ProxyCatalog::read(const QString& path)
{
    auto result = std::make_shared<ProxyCatalog>();
    result->path_ = QFileInfo(path).absoluteFilePath(); result->root_ = QFileInfo(path).absolutePath();
    const auto bytes = readManifest(result->path_);
    const auto document = QJsonDocument::fromJson(bytes);
    check(document.isObject(), QStringLiteral("代理清单不是有效 JSON 对象"));
    const auto data = document.object();
    check(data.size() == 6 && data.value("schema").toInt() == 1
          && data.value("mapping") == "quad-marker-cfr-1to1-v1", QStringLiteral("代理关联版本或映射方式不受支持"));
    result->id_ = uuid(data, "id"); result->revision_ = uuid(data, "revision");
    const auto entries = data.value("sources").toArray(), order = data.value("tracks").toArray();
    check(entries.size() == 4 && order.size() == 4, QStringLiteral("四路代理清单范围不完整"));
    QHash<QString, ProxySourceIdentity> sources;
    QSet<QString> identities, files;
    for (const auto& value : entries) {
        const auto entry = value.toObject(), proxy = entry.value("proxy").toObject(), timing = entry.value("timing").toObject();
        ProxySourceIdentity source;
        source.id = uuid(entry, "id"); source.revision = uuid(entry, "revision");
        source.proxyId = uuid(proxy, "id"); source.proxyRevision = uuid(proxy, "revision");
        source.timingSha256 = digestValue(timing, "sha256");
        check(entry.size() == 5 && proxy.size() == 6 && timing.size() == 4 && timing.value("frames").toInt() == 90
            && timing.value("numerator").toInt() == 60000 && timing.value("denominator").toInt() == 1001
            && proxy.value("sourceId").toString() == source.id && proxy.value("sourceRevision").toString() == source.revision
            && proxy.value("timingSha256").toString() == source.timingSha256,
            QStringLiteral("代理与原件的来源修订或帧映射不一致"));
        source.original = decodeFile(entry.value("file").toObject(), 1920, 1080);
        source.proxy = decodeFile(proxy.value("file").toObject(), 640, 360);
        check(source.original.color == source.proxy.color, QStringLiteral("代理/原件色彩解释登记不一致"));
        for (const auto& identity : {source.id, source.proxyId}) {
            check(!identities.contains(identity), QStringLiteral("代理清单存在重复身份")); identities.insert(identity);
        }
        for (const auto& name : {source.original.name, source.proxy.name}) {
            check(!files.contains(name.toCaseFolded()), QStringLiteral("代理清单存在重复路径")); files.insert(name.toCaseFolded());
        }
        sources.insert(source.id, source);
    }
    QSet<QString> referenced;
    for (int i = 0; i < 4; ++i) {
        const auto sourceId = order[i].toString();
        check(sources.contains(sourceId) && !referenced.contains(sourceId), QStringLiteral("四路来源身份重复或不存在"));
        referenced.insert(sourceId); result->sources_[i] = sources[sourceId];
    }
    result->sha256_ = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    return result;
}
QString ProxyCatalog::path(const ProxyFileIdentity& file) const
{
    const auto path = QDir(root_).filePath(file.name);
    const QFileInfo info(path);
    check(info.isFile() && !info.isSymLink() && QFileInfo(info.canonicalFilePath()).absolutePath() == QDir(root_).canonicalPath(),
          QStringLiteral("代理/原件缺失或超出清单目录：") + file.name);
    return path;
}
void ProxyCatalog::verify(bool proxies, const std::atomic_bool* cancelled) const
{
    running(cancelled);
    check(QCryptographicHash::hash(readManifest(path_), QCryptographicHash::Sha256).toHex() == sha256_.toLatin1(),
          QStringLiteral("代理清单已变化，请重新建立预览快照"));
    for (const auto& source : sources_) {
        verifyFile(path(source.original), source.original, cancelled);
        if (proxies) verifyFile(path(source.proxy), source.proxy, cancelled);
    }
}
QJsonObject ProxyCatalog::evidence() const
{
    QJsonArray sources;
    for (const auto& source : sources_) sources.append(QJsonObject{{"sourceId", source.id}, {"sourceRevision", source.revision},
        {"sourceSha256", source.original.sha256}, {"proxyId", source.proxyId}, {"proxyRevision", source.proxyRevision},
        {"proxySha256", source.proxy.sha256}, {"timingSha256", source.timingSha256}, {"color", source.original.color}});
    return {{"catalogId", id_}, {"catalogRevision", revision_}, {"catalogSha256", sha256_}, {"sources", sources}};
}
ProxyMediaSnapshot::ProxyMediaSnapshot(const ProxyCatalog& catalog, bool proxies, const std::atomic_bool* cancelled)
    : directory_(QDir::tempPath() + QStringLiteral("/sceneforge-proxy-probe-XXXXXX"))
{
    check(directory_.isValid(), QStringLiteral("无法创建代理预览副本目录"));
    catalog.verify(proxies, cancelled);
    for (int i = 0; i < 4; ++i) {
        const auto& source = catalog.sources()[i];
        const auto& file = proxies ? source.proxy : source.original;
        paths_[i] = directory_.filePath(QString::number(i) + QStringLiteral(".mp4"));
        QFile output(paths_[i]);
        check(output.open(QIODevice::WriteOnly | QIODevice::NewOnly), QStringLiteral("无法建立代理预览副本"));
        verifyFile(catalog.path(file), file, cancelled, &output);
        check(output.flush(), QStringLiteral("无法保存代理预览副本"));
    }
    catalog.verify(proxies, cancelled);
}
} // 命名空间 sceneforge::probe
