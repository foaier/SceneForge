#pragma once

#include <QJsonObject>
#include <QTemporaryDir>
#include <array>
#include <atomic>
#include <memory>

namespace sceneforge::probe {

struct ProxyFileIdentity {
    QString name, sha256;
    qint64 bytes = 0;
    QJsonObject color;
};

struct ProxySourceIdentity {
    QString id, revision, proxyId, proxyRevision, timingSha256;
    ProxyFileIdentity original, proxy;
};

// 独立原型的持久来源快照；播放期间及定位/回切不能重新解释已捕获的关联。
class ProxyCatalog final {
public:
    static std::shared_ptr<const ProxyCatalog> read(const QString& path);
    void verify(bool proxies, const std::atomic_bool* cancelled = nullptr) const;
    QString path(const ProxyFileIdentity& file) const;
    QJsonObject evidence() const;
    const std::array<ProxySourceIdentity, 4>& sources() const { return sources_; }
private:
    QString path_, root_, sha256_, id_, revision_;
    std::array<ProxySourceIdentity, 4> sources_;
};

// 引擎仅打开本次已核验的副本，外部同名替换不能改变已开始读取的媒体。
class ProxyMediaSnapshot final {
public:
    ProxyMediaSnapshot(const ProxyCatalog& catalog, bool proxies, const std::atomic_bool* cancelled);
    const std::array<QString, 4>& paths() const { return paths_; }
private:
    QTemporaryDir directory_;
    std::array<QString, 4> paths_;
};

} // 命名空间 sceneforge::probe
