#pragma once
#include "sequencemediasession.h"
#include "sequencerenderrequest.h"
#include "../platform/mediatemporarydirectory.h"

namespace sceneforge::media {
// 父进程持有任务目录与来源会话；调用者在采用/播放前仍须核对当前作品上下文。
class SequenceMixSnapshot final {
public:
    bool prepare(const QString& workerPath, std::shared_ptr<const SequenceMediaSession> session,
        qint64 firstSample, qint64 endSample, const std::atomic_bool& cancelled, QString* error,
        int timeoutMilliseconds = 180000, qint64 maximumBytes = 2LL * 1024 * 1024 * 1024,
        const QString& multicamGroupId = {}, bool bypassAudioEffects = false);
    QString path() const;
    WaveAudioInfo format() const;
    SequenceMixReceipt receipt() const { return m_receipt; }
    bool matchesContext(const project::ProjectInfo& project, const project::ProjectDraft& draft) const;
    bool verifySources(const std::atomic_bool& cancelled, QString* error, int timeoutMilliseconds = 180000) const;
private:
    std::unique_ptr<platform::MediaTemporaryDirectory> m_directory;
    std::shared_ptr<const SequenceMediaSession> m_session;
    SequenceMixReceipt m_receipt;
};
} // 命名空间 sceneforge::media
