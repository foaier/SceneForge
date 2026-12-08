#include "sequencemulticamrender.h"
#include "sequencemulticamview.h"
#include "sequencemltvideosource.h"
#include "sequencetransitionrender.h"
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace sceneforge::media {
struct SequenceMulticamRenderer::State {
    SequenceRenderSnapshot snapshot;
    SequenceMulticamView view;
    QSize size;
    std::shared_ptr<std::atomic_bool> cancelled;
    std::unique_ptr<SequenceVideoSourcePool> pool;
    QSize poolSize, poolCanvas;
    QList<project::ResolvedVideoTransition> transitions;
};
SequenceMulticamRenderer::SequenceMulticamRenderer() = default;
SequenceMulticamRenderer::~SequenceMulticamRenderer() = default;
qint64 SequenceMulticamRenderer::endFrame() const { return m_state ? m_state->view.endFrame : 0; }
bool SequenceMulticamRenderer::prepare(const SequenceRenderSnapshot& snapshot, const QString& groupId, QSize size,
    std::shared_ptr<std::atomic_bool> cancelled, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (m_state || !cancelled || cancelled->load()) return fail(QStringLiteral("多机位预览已使用或取消。"));
    auto state = std::make_unique<State>();
    if (!resolveSequenceMulticamView(snapshot.sequence, groupId, &state->view, error)) return false;
    if (!project::resolveSequenceActiveTransitions(snapshot.sequence, &state->transitions, error)) return false;
    const auto tile = sequenceMulticamTile(state->view, size, 0);
    if (!validSequenceMulticamDisplay(snapshot.sequence, state->view, size))
        return fail(QStringLiteral("预览尺寸不足以显示全部机位及效果画幅，请提高规格或调整版本画幅。"));
    state->snapshot = snapshot; state->size = size; state->cancelled = cancelled;
    // 格内按实际像素画幅适配原始素材，不拉伸或裁掉机位边缘。
    state->pool = std::make_unique<SequenceVideoSourcePool>(tile.width(), tile.height(), cancelled);
    state->poolSize = tile.size();
    m_state = std::move(state); return true;
}
bool SequenceMulticamRenderer::readFrame(qint64 position, SequenceVideoFrame* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!m_state || !output || position < m_state->view.firstFrame || position >= m_state->view.endFrame)
        return fail(QStringLiteral("多机位定位超出共同区间。"));
    auto& state = *m_state; const auto& sequence = state.snapshot.sequence;
    try {
        SequenceVideoFrame result{position, state.size.width(), state.size.height(),
            QByteArray(qsizetype(state.size.width()) * state.size.height() * 8, '\0')};
        for (qsizetype offset = 6; offset < result.rgba64.size(); offset += 8)
            qToLittleEndian<quint16>(65535, result.rgba64.data() + offset);
        for (int index = 0; index <= state.view.cameraIds.size(); ++index) {
            if (state.cancelled->load()) return fail(QStringLiteral("多机位画面准备已取消。"));
            const project::SequenceVideoClip* selected = nullptr;
            for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) {
                const bool match = index < state.view.cameraIds.size() ? clip.id == state.view.cameraIds[index]
                    : track.id == state.view.outputTrackId && position >= clip.startFrame
                        && position < clip.startFrame + project::sequenceVideoFrameCount(clip, sequence.frameRate);
                if (match) selected = &clip;
            }
            const SequenceRenderSource* source = nullptr; qint64 nativeFrame = 0;
            if (selected) {
                source = findSequenceRenderSource(state.snapshot, selected->source.assetId, selected->source.streamIndex);
                if (!source) return fail(QStringLiteral("多机位片段来源已丢失。"));
                nativeFrame = project::sequenceVideoSourcePosition(*selected, sequence.frameRate, position - selected->startFrame);
            } else if (index < state.view.cameraIds.size()) return fail(QStringLiteral("原机位片段已丢失。"));
            const auto tile = sequenceMulticamTile(state.view, state.size, index);
            QByteArray pixels;
            const bool outputTransition = index == state.view.cameraIds.size()
                && std::any_of(state.transitions.cbegin(), state.transitions.cend(), [&](const auto& value) {
                    return value.window.trackId == state.view.outputTrackId && position >= value.window.firstFrame && position < value.window.endFrame;
                });
            const bool effects = outputTransition || (selected && source && std::any_of(selected->effects.cbegin(), selected->effects.cend(), [&](const auto& effect) {
                return effect.enabled && nativeFrame >= effect.firstFrame && nativeFrame < effect.endFrame;
            }));
            // 效果格展示版本画布的完整构图，不能把非等比例网格当成新的剪辑画幅。
            const QSize canvas = effects ? QSize(sequence.width, sequence.height) : QSize{};
            const QSize area = effects ? canvas.scaled(tile.size(), Qt::KeepAspectRatio) : tile.size();
            if (area.isEmpty()) return fail(QStringLiteral("网格尺寸不足以显示此版本画幅，请提高预览规格。"));
            if (state.poolSize != area || state.poolCanvas != canvas) {
                state.pool.reset(); state.pool = std::make_unique<SequenceVideoSourcePool>(area.width(), area.height(), state.cancelled, canvas);
                state.poolSize = area; state.poolCanvas = canvas;
            }
            if (effects) {
                QImage inner(area, QImage::Format_RGBA64); inner.fill(Qt::black);
                if (outputTransition) {
                    const auto track = std::find_if(sequence.videoTracks.cbegin(), sequence.videoTracks.cend(), [&](const auto& value) { return value.id == state.view.outputTrackId; });
                    if (track == sequence.videoTracks.cend()
                        || !renderSequenceVideoTrack(state.snapshot, state.pool.get(), *track, state.transitions, position, *state.cancelled, &inner, error)) return false;
                } else if (!compositeSequenceEffectLayer(&inner, state.pool->renderLayer(*source, nativeFrame, selected->effects), error)) return false;
                QImage composite(tile.size(), QImage::Format_RGBA64); composite.fill(Qt::black);
                const QPoint offset((tile.width() - area.width()) / 2, (tile.height() - area.height()) / 2);
                for (int y = 0; y < inner.height(); ++y)
                    std::memcpy(composite.scanLine(y + offset.y()) + offset.x() * 8, inner.constScanLine(y), size_t(inner.width()) * 8);
                pixels = QByteArray(reinterpret_cast<const char*>(composite.constBits()), composite.sizeInBytes());
            } else pixels = state.pool->render(source, nativeFrame);
            if (pixels.size() != qsizetype(tile.width()) * tile.height() * 8) return fail(QStringLiteral("机位画面长度异常。"));
            for (int y = 0; y < tile.height(); ++y)
                std::memcpy(result.rgba64.data() + ((tile.y() + y) * qsizetype(result.width) + tile.x()) * 8,
                    pixels.constData() + qsizetype(y) * tile.width() * 8, size_t(tile.width()) * 8);
        }
        if (state.cancelled->load()) return fail(QStringLiteral("多机位画面准备已取消。"));
        *output = std::move(result); return true;
    } catch (const std::exception& exception) { return fail(QString::fromUtf8(exception.what())); }
}
} // 命名空间 sceneforge::media
