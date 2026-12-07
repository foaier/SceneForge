#pragma once
#include "audiodecodesnapshot.h"
#include "pcmmixrenderer.h"
#include <QVariantMap>
#include <memory>

namespace sceneforge::media {
// 临时混音及所有已核验输入在同一生命周期内保留，播放结束后一起回收。
class SoundMixFile final {
public:
    SoundMixFile();
    bool prepare(const QString& root, const QVariantMap& plan, qint64 firstFrame, qint64 endFrame,
                 const std::atomic_bool& cancelled, const std::function<void()>& progress = {});
    bool verifySources(const std::atomic_bool& cancelled, QString* error, const std::function<void()>& progress = {}) const;
    QString path() const { return m_path; }
    PcmMixResult analysis() const { return m_analysis; }
private:
    platform::MediaTemporaryDirectory m_directory;
    QString m_path;
    PcmMixResult m_analysis;
    QList<std::shared_ptr<AudioDecodeSnapshot>> m_sources;
};
} // 命名空间 sceneforge::media
