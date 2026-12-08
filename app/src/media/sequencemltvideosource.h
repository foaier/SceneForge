#pragma once
#include "sequencerendersnapshot.h"
#include "sequenceeffectrender.h"
#include <Mlt.h>
#include <QSize>
#include <memory>

namespace sceneforge::media {
// 只在请求图像时解码；池同时保留一个原生解码器，镜头数量不扩张解码缓存。
class SequenceVideoSourcePool final {
public:
    SequenceVideoSourcePool(int width, int height, std::shared_ptr<std::atomic_bool> cancelled, QSize canvasSize = {});
    ~SequenceVideoSourcePool();
    QByteArray render(const SequenceRenderSource* source, qint64 position);
    SequenceEffectLayer renderLayer(const SequenceRenderSource& source, qint64 position, const QList<project::SequenceVideoEffect>& effects);
    QString error;
private:
    struct State;
    std::unique_ptr<State> m_state;
};
std::unique_ptr<Mlt::Producer> sequenceVideoSource(Mlt::Profile& profile, const SequenceRenderSource* source,
    qint64 length, const std::shared_ptr<SequenceVideoSourcePool>& pool, const project::SequenceVideoClip* clip = nullptr);
} // 命名空间 sceneforge::media
