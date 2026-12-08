#pragma once
#include "sequencemediasession.h"
#include "sequencerendersnapshot.h"
#include "sequencepicture.h"

namespace sceneforge::media {
// 适配现有不透明视频轨：高序号可见轨覆盖低序号，空隙回落到底轨/黑场。
// 不经默认 loader，所有实际来源先显式转换为相同的普通屏幕显示空间。
class SequenceMltVideoGraph final {
public:
    SequenceMltVideoGraph();
    ~SequenceMltVideoGraph();
    bool prepare(const SequenceRenderSnapshot& snapshot, std::shared_ptr<std::atomic_bool> cancelled, QString* error,
        QSize displaySize = {}, const QString& multicamGroupId = {});
    bool prepare(std::shared_ptr<const SequenceMediaSession> session, std::shared_ptr<std::atomic_bool> cancelled, QString* error);
    bool readFrame(qint64 position, SequenceVideoFrame* output, QString* error);
    bool finish(QString* error);
    qint64 frameCount() const;
private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // 命名空间 sceneforge::media
