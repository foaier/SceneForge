#include "sequencemltvideograph.h"
#include "sequencemltvideosource.h"
#include "sequencevideocolor.h"
#include "sequencegraphicrender.h"
#include "sequencesubtitlerender.h"
#include "sequenceimagerender.h"
#include "sequencemulticamrender.h"
#include "sequencelayeredrender.h"
#include "../project/sequencemotionbinding.h"
#include <algorithm>
#include <stdexcept>

namespace sceneforge::media {
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toUtf8().toStdString()); }
}
struct SequenceMltVideoGraph::State {
    std::shared_ptr<const SequenceMediaSession> session;
    std::shared_ptr<const SequenceRenderSnapshot> snapshot;
    std::shared_ptr<std::atomic_bool> cancelled;
    std::shared_ptr<SequenceVideoSourcePool> sources;
    Mlt::Profile profile;
    QSize displaySize;
    qint64 frames = 0;
    bool finished = false;
    bool layered = false;
    QList<project::ResolvedVideoTransition> transitions;
    QString error;
    std::unique_ptr<Mlt::Tractor> graph;
    SequenceImageRenderer images;
    std::unique_ptr<SequenceMulticamRenderer> multicam;
};
SequenceMltVideoGraph::SequenceMltVideoGraph() = default;
SequenceMltVideoGraph::~SequenceMltVideoGraph() = default;
qint64 SequenceMltVideoGraph::frameCount() const { return m_state ? m_state->frames : 0; }
bool SequenceMltVideoGraph::prepare(std::shared_ptr<const SequenceMediaSession> session, std::shared_ptr<std::atomic_bool> cancelled, QString* error)
{
    if (error) error->clear();
    if (!session || !cancelled || m_state) { if (error) *error = QStringLiteral("实际序列画面会话未准备或已使用。"); return false; }
    SequenceRenderSnapshot snapshot;
    if (!session->verifySources(*cancelled, error) || !makeSequenceRenderSnapshot(*session, &snapshot, error) || !prepare(snapshot, cancelled, error)) return false;
    m_state->session = std::move(session); return true;
}
bool SequenceMltVideoGraph::prepare(const SequenceRenderSnapshot& snapshot, std::shared_ptr<std::atomic_bool> cancelled, QString* error, QSize displaySize,
    const QString& multicamGroupId)
{
    if (error) error->clear();
    try {
        require(!m_state && cancelled, QStringLiteral("实际序列画面图未准备或已使用。"));
        require(!cancelled->load(), QStringLiteral("序列画面准备已取消。"));
        static_assert(LIBMLT_VERSION_INT == ((7 << 16) + (42 << 8)));
        require(mlt_version_get_int() == LIBMLT_VERSION_INT, QStringLiteral("视频引擎运行库与已验证版本不符。"));
        QString failure; require(verifySequenceRenderSources(snapshot, *cancelled, &failure), failure);
        const auto& sequence = snapshot.sequence; const FrameTime clock(sequence.frameRate);
        require(project::validateSequenceMotionBindings(sequence,&failure),failure);
        SequencePictureRequest extent; extent.snapshot = snapshot; extent.endFrame = 1; extent.displaySize = displaySize;
        require(validSequencePictureRange(extent), QStringLiteral("预览尺寸或画幅比例不符，请降低规格并保持原画幅。"));
        auto state = std::make_unique<State>(); state->cancelled = cancelled;
        state->displaySize = sequencePictureSize(extent);
        state->snapshot = std::make_shared<const SequenceRenderSnapshot>(snapshot);
        require(project::resolveSequenceActiveTransitions(sequence, &state->transitions, &failure), failure);
        state->layered = !state->transitions.isEmpty();
        if (!multicamGroupId.isEmpty()) {
            state->multicam = std::make_unique<SequenceMulticamRenderer>();
            require(state->multicam->prepare(snapshot, multicamGroupId, state->displaySize, cancelled, &failure), failure);
            state->frames = state->multicam->endFrame(); m_state = std::move(state); return true;
        }
        require(validateSequenceGraphicFonts(sequence, &failure), failure);
        require(validateSequenceSubtitleFonts(snapshot.subtitles,&failure),failure);
        require(state->images.prepare(snapshot, state->displaySize, cancelled, &failure), failure);
        for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips)
            state->frames = std::max<qint64>(state->frames, frameAtBoundary(clip.end, sequence.frameRate));
        for (const auto& binding : sequence.subtitleBindings) {
            const auto end = binding.startSample+(binding.sourceOutMilliseconds-binding.sourceInMilliseconds)*48;
            state->frames = std::max(state->frames,clock.frameAtSample(end-1,48000)+1);
        }
        for (const auto& source : snapshot.sources) if (source.probe.mediaType == "video") {
            SequenceDisplayInput input; require(sequenceVideoDisplayInput(source.probe, &input, &failure), failure);
        }
        for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) {
            state->frames = std::max(state->frames, clip.startFrame + project::sequenceVideoFrameCount(clip, sequence.frameRate));
            state->layered = state->layered || !clip.effects.isEmpty();
        }
        for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) {
            const auto end = clip.startSample + project::sequenceAudioSampleCount(clip);
            state->frames = std::max(state->frames, clock.frameAtSample(end - 1, 48000) + 1);
        }
        require(state->frames > 0, QStringLiteral("实际序列没有可显示范围。"));
        auto& profile = state->profile;
        profile.set_width(state->displaySize.width()); profile.set_height(state->displaySize.height());
        profile.set_frame_rate(sequence.frameRate.numerator, sequence.frameRate.denominator); profile.set_sample_aspect(1, 1);
        profile.set_display_aspect(sequence.width, sequence.height); profile.set_progressive(1); profile.set_colorspace(709); profile.set_explicit(1);
        state->sources = std::make_shared<SequenceVideoSourcePool>(state->displaySize.width(), state->displaySize.height(), cancelled, QSize(sequence.width, sequence.height));
        state->graph = std::make_unique<Mlt::Tractor>(profile);
        auto background = sequenceVideoSource(profile, nullptr, state->frames, state->sources);
        require(state->graph->set_track(*background, 0) == 0, QStringLiteral("无法建立序列黑场底轨。"));
        int index = 1;
        for (const auto& track : sequence.videoTracks) {
            if (!track.visible || track.clips.isEmpty()) continue;
            auto clips = track.clips;
            std::sort(clips.begin(), clips.end(), [](const auto& a, const auto& b) { return a.startFrame < b.startFrame; });
            Mlt::Playlist playlist(profile); qint64 cursor = 0;
            for (const auto& clip : clips) {
                if (clip.startFrame > cursor) require(playlist.blank(int(clip.startFrame - cursor - 1)) == 0, QStringLiteral("无法建立镜头间空隙。"));
                const auto* source = findSequenceRenderSource(*state->snapshot, clip.source.assetId, clip.source.streamIndex);
                require(source != nullptr, QStringLiteral("视频片段的实际来源已失效。"));
                const auto length = project::sequenceVideoFrameCount(clip, sequence.frameRate);
                auto producer = sequenceVideoSource(profile, source, length, state->sources, &clip);
                require(playlist.append(*producer, 0, int(length - 1)) == 0, QStringLiteral("无法接入片段实际源帧范围。"));
                cursor = clip.startFrame + length;
            }
            if (cursor < state->frames) require(playlist.blank(int(state->frames - cursor - 1)) == 0, QStringLiteral("无法建立视频轨尾部空隙。"));
            playlist.set("hide", 2);
            require(state->graph->set_track(playlist, index++) == 0, QStringLiteral("无法接入实际视频轨。"));
        }
        require(!cancelled->load(), QStringLiteral("序列画面准备已取消。"));
        m_state = std::move(state); return true;
    } catch (const std::exception& exception) { if (error) *error = QString::fromUtf8(exception.what()); return false; }
}
bool SequenceMltVideoGraph::readFrame(qint64 position, SequenceVideoFrame* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!m_state || !output || position < 0 || position >= m_state->frames) return fail(QStringLiteral("序列画面读取范围无效。"));
    auto& state = *m_state;
    if (state.finished) return fail(QStringLiteral("序列画面读取已结束，请建立新会话。"));
    if (!state.error.isEmpty()) return fail(state.error);
    try {
        require(!state.cancelled->load(), QStringLiteral("序列画面读取已取消。"));
        if (state.multicam) {
            QString failure; require(state.multicam->readFrame(position, output, &failure), failure); return true;
        }
        if (state.layered) {
            SequenceVideoFrame result; QString failure;
            require(renderSequenceVideoLayers(*state.snapshot, state.sources.get(), state.displaySize, position, *state.cancelled, &result, &failure, state.transitions), failure);
            require(compositeSequenceGraphics(state.snapshot->sequence, &result, &failure, &state.images), failure);
            require(compositeSequenceSubtitles(state.snapshot->subtitles,state.snapshot->sequence.frameRate,&result,&failure),failure);
            require(!state.cancelled->load(), QStringLiteral("序列画面读取已取消。"));
            *output = std::move(result); return true;
        }
        require(state.graph->seek(int(position)) == 0, QStringLiteral("序列画面定位失败。"));
        std::unique_ptr<Mlt::Frame> frame(state.graph->get_frame());
        require(frame && frame->is_valid(), QStringLiteral("无法取得实际序列画面。"));
        int width = state.displaySize.width(), height = state.displaySize.height(); auto format = mlt_image_rgba64;
        const auto* pixels = frame->get_image(format, width, height);
        require(state.sources->error.isEmpty(), state.sources->error);
        // tractor 不保留原色字段；仅对已统一转换的本图校验其余标签并采用固定输出契约。
        require(pixels && format == mlt_image_rgba64 && width == state.displaySize.width() && height == state.displaySize.height()
            && !frame->get_int("test_image") && frame->get_int("color_trc") == 13 && frame->get_int("full_range") == 1,
            QStringLiteral("序列显示画面的格式、尺寸或色彩范围异常。"));
        SequenceVideoFrame result{position, width, height, QByteArray(reinterpret_cast<const char*>(pixels), qsizetype(width) * height * 8)};
        QString graphicsError;
        require(compositeSequenceGraphics(state.snapshot->sequence, &result, &graphicsError, &state.images), graphicsError);
        require(compositeSequenceSubtitles(state.snapshot->subtitles,state.snapshot->sequence.frameRate,&result,&graphicsError),graphicsError);
        require(!state.cancelled->load(), QStringLiteral("序列画面读取已取消。"));
        *output = std::move(result); return true;
    } catch (const std::exception& exception) { state.error = QString::fromUtf8(exception.what()); return fail(state.error); }
}
bool SequenceMltVideoGraph::finish(QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!m_state || m_state->finished) return fail(QStringLiteral("序列画面图未准备或已经结束。"));
    auto& state = *m_state; state.finished = true;
    if (!state.error.isEmpty()) return fail(state.error);
    if (!verifySequenceRenderSources(*state.snapshot, *state.cancelled, &state.error)
        || (state.session && !state.session->verifySources(*state.cancelled, &state.error))) return fail(state.error);
    return true;
}
} // 命名空间 sceneforge::media
