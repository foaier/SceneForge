#pragma once
#include "sequenceaudioreader.h"
#include "sequencemediasession.h"

namespace sceneforge::media {
struct SequenceAudioBlock {
    qint64 firstSample = 0;
    qint64 sampleCount = 0;
    QByteArray pcm; // 48 kHz、双声道交错 float32，小端；仍保留超满幅余量。
};
// 仅用于独立媒体进程；工厂必须先在受控模块目录初始化，图只在创建它的线程读取。
class SequenceMltAudioGraph final {
public:
    SequenceMltAudioGraph();
    ~SequenceMltAudioGraph();
    SequenceMltAudioGraph(const SequenceMltAudioGraph&) = delete;
    SequenceMltAudioGraph& operator=(const SequenceMltAudioGraph&) = delete;
    bool prepare(std::shared_ptr<const SequenceMediaSession> session, std::shared_ptr<std::atomic_bool> cancelled, QString* error);
    bool prepare(const SequenceRenderSnapshot& snapshot, std::shared_ptr<std::atomic_bool> cancelled, QString* error);
    bool readFrame(qint64 frame, SequenceAudioBlock* output, QString* error);
    // 发布成功结果前必须复核原件和派生缓存；结束后不可再读取或复用当前图。
    // 调用方仍须用会话 matchesContext 核对当前作品修订，不能仅凭媒体完整性接受旧任务。
    bool finish(QString* error);
    qint64 frameCount() const;
    qint64 contentSamples() const;
private:
    bool buildGraph(QString* error);
    struct State;
    std::unique_ptr<State> m_state;
};
} // 命名空间 sceneforge::media
