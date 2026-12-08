#pragma once
#include "sequencepicture.h"
#include <memory>

namespace sceneforge::media {
// 一次只打开一个原生解码器，将同一序列时刻的全部机位合成有界画面。
class SequenceMulticamRenderer final {
public:
    SequenceMulticamRenderer();
    ~SequenceMulticamRenderer();
    bool prepare(const SequenceRenderSnapshot& snapshot, const QString& groupId, QSize size,
        std::shared_ptr<std::atomic_bool> cancelled, QString* error);
    bool readFrame(qint64 position, SequenceVideoFrame* output, QString* error);
    qint64 endFrame() const;
private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // 命名空间 sceneforge::media
