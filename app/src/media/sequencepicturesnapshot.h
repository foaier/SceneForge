#pragma once
#include "sequencepicture.h"
#include "sequencepicturecache.h"
#include "sequencemediasession.h"
#include "../platform/mediatemporarydirectory.h"

namespace sceneforge::media {
// 父进程持有不可变帧块和来源会话，读取时校验帧摘要；采用前仍需核对作品上下文。
class SequencePictureSnapshot final {
public:
    bool prepare(const QString& workerPath, std::shared_ptr<const SequenceMediaSession> session,
        qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled, QString* error,
        int timeoutMilliseconds = 180000, qint64 maximumBytes = maximumSequencePictureBytes, QSize displaySize = {},
        const SequencePictureCacheOptions& cache = {}, const QString& multicamGroupId = {});
    bool readFrame(qint64 position, const std::atomic_bool& cancelled, SequenceVideoFrame* output, QString* error) const;
    bool verifySources(const std::atomic_bool& cancelled, QString* error) const;
    bool matchesContext(const project::ProjectInfo& project, const project::ProjectDraft& draft) const;
    QString path() const;
    SequencePictureReceipt receipt() const { return m_receipt; }
    QString cacheState() const { return m_cacheState; }
private:
    std::unique_ptr<platform::MediaTemporaryDirectory> m_directory;
    std::shared_ptr<const SequenceMediaSession> m_session;
    SequencePictureReceipt m_receipt;
    QString m_cacheState = "disabled";
};
} // 命名空间 sceneforge::media
