#include "sequencemltaudiograph.h"
#include <Mlt.h>
#include <QtEndian>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace sceneforge::media {
namespace {
void checked(bool condition, const QString& message)
{ if (!condition) throw std::runtime_error(message.toUtf8().toStdString()); }
struct TrackSource {
    std::shared_ptr<SequenceAudioReader> reader;
    std::shared_ptr<std::atomic_bool> cancelled;
    FrameTime clock;
    int trackIndex = -1;
    QString error;
};
using TrackOwner = std::shared_ptr<TrackSource>;
int getTrackFrame(mlt_producer producer, mlt_frame_ptr result, int) noexcept
{
    const auto owner = static_cast<TrackOwner*>(mlt_properties_get_data(MLT_PRODUCER_PROPERTIES(producer), "sceneforge_source", nullptr));
    *result = mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
    if (!owner || !*result) return 1;
    auto& source = **owner;
    if (!source.error.isEmpty()) return 1;
    try {
        checked(!source.cancelled->load(), QStringLiteral("序列声音渲染已取消。"));
        const auto position = mlt_producer_position(producer);
        const qint64 first = source.clock.sampleAt(position, 48000), end = source.clock.sampleAt(position + 1, 48000);
        std::vector<StereoSample> samples(static_cast<size_t>(end - first), {0, 0});
        if (source.trackIndex >= 0)
            checked(source.reader->readTrack(source.trackIndex, first, end - first, *source.cancelled, &samples, &source.error), source.error);
        const int bytes = static_cast<int>(samples.size() * 2 * sizeof(float));
        std::unique_ptr<void, decltype(&std::free)> buffer(std::malloc(bytes), &std::free);
        checked(buffer != nullptr, QStringLiteral("无法分配序列声音帧。"));
        auto* values = static_cast<float*>(buffer.get());
        for (size_t index = 0; index < samples.size(); ++index) for (int channel = 0; channel < 2; ++channel) {
            const float value = static_cast<float>(samples[index][channel]);
            checked(std::isfinite(value), QStringLiteral("序列声音帧超出有限浮点范围。"));
            values[index * 2 + channel] = value;
        }
        mlt_frame_set_position(*result, position);
        mlt_frame_set_audio(*result, buffer.release(), mlt_audio_f32le, bytes, std::free);
        const auto properties = MLT_FRAME_PROPERTIES(*result);
        mlt_properties_set_int(properties, "audio_frequency", 48000);
        mlt_properties_set_int(properties, "audio_channels", 2);
        mlt_properties_set_int(properties, "audio_samples", static_cast<int>(end - first));
        mlt_producer_prepare_next(producer); return 0;
    } catch (const std::exception& exception) { source.error = QString::fromUtf8(exception.what()); return 1; }
    catch (...) { source.error = QStringLiteral("序列声音帧读取异常。"); return 1; }
}
std::unique_ptr<Mlt::Producer> trackProducer(Mlt::Profile& profile, const TrackOwner& source, int frameCount)
{
    const auto raw = mlt_producer_new(profile.get_profile());
    checked(raw != nullptr, QStringLiteral("无法创建序列声音来源。"));
    auto producer = std::make_unique<Mlt::Producer>(raw); mlt_producer_close(raw);
    auto owner = std::make_unique<TrackOwner>(source);
    checked(producer->set("sceneforge_source", owner.get(), 0, [](void* value) { delete static_cast<TrackOwner*>(value); }) == 0,
        QStringLiteral("无法登记序列声音来源归属。"));
    owner.release(); raw->get_frame = getTrackFrame;
    producer->set("length", frameCount); producer->set("eof", "pause"); producer->set("hide", 1);
    checked(producer->set_in_and_out(0, frameCount - 1) == 0, QStringLiteral("无法设置序列声音范围。"));
    Mlt::Filter conversion(profile, "audioconvert");
    checked(conversion.is_valid() && producer->attach(conversion) == 0, QStringLiteral("媒体声音格式模块不可用。"));
    return producer;
}
}
struct SequenceMltAudioGraph::State {
    std::shared_ptr<const SequenceMediaSession> session;
    std::shared_ptr<const SequenceRenderSnapshot> snapshot;
    std::shared_ptr<SequenceAudioReader> reader;
    std::shared_ptr<std::atomic_bool> cancelled;
    Mlt::Profile profile;
    std::vector<TrackOwner> sources;
    qint64 samples = 0, frames = 0;
    bool finished = false;
    QString error;
    std::unique_ptr<Mlt::Tractor> graph;
};
SequenceMltAudioGraph::SequenceMltAudioGraph() = default;
SequenceMltAudioGraph::~SequenceMltAudioGraph() = default;
qint64 SequenceMltAudioGraph::frameCount() const { return m_state ? m_state->frames : 0; }
qint64 SequenceMltAudioGraph::contentSamples() const { return m_state ? m_state->samples : 0; }
bool SequenceMltAudioGraph::prepare(std::shared_ptr<const SequenceMediaSession> session,
    std::shared_ptr<std::atomic_bool> cancelled, QString* error)
{
    if (error) error->clear();
    if (!session || !cancelled || m_state) { if (error) *error = QStringLiteral("序列声音图尚未就绪或已被使用。"); return false; }
    SequenceRenderSnapshot snapshot;
    if (!session->verifySources(*cancelled, error) || !makeSequenceRenderSnapshot(*session, &snapshot, error)
        || !prepare(snapshot, cancelled, error)) return false;
    m_state->session = std::move(session); return true;
}
bool SequenceMltAudioGraph::prepare(const SequenceRenderSnapshot& snapshot,
    std::shared_ptr<std::atomic_bool> cancelled, QString* error)
{
    if (error) error->clear();
    try {
        static_assert(LIBMLT_VERSION_INT == ((7 << 16) + (42 << 8)));
        checked(mlt_version_get_int() == LIBMLT_VERSION_INT, QStringLiteral("媒体混音运行库版本与已验证版本不符。"));
        checked(!m_state && cancelled, QStringLiteral("序列声音图尚未就绪或已被使用。"));
        checked(!cancelled->load(), QStringLiteral("序列声音图准备已取消。"));
        QString failure;
        auto state = std::make_unique<State>(); state->cancelled = cancelled;
        state->snapshot = std::make_shared<const SequenceRenderSnapshot>(snapshot);
        checked(verifySequenceRenderSources(*state->snapshot, *cancelled, &failure), failure);
        state->reader = std::make_shared<SequenceAudioReader>(state->snapshot);
        const auto& sequence = state->snapshot->sequence; const FrameTime clock(sequence.frameRate);
        state->samples = state->reader->lengthSamples();
        checked(state->samples > 0, QStringLiteral("实际序列没有可渲染范围。"));
        state->frames = clock.frameAtSample(state->samples - 1, 48000) + 1;
        state->profile.set_width(sequence.width); state->profile.set_height(sequence.height);
        state->profile.set_frame_rate(sequence.frameRate.numerator, sequence.frameRate.denominator);
        state->profile.set_sample_aspect(1, 1); state->profile.set_display_aspect(sequence.width, sequence.height);
        state->profile.set_progressive(1); state->profile.set_colorspace(709); state->profile.set_explicit(1);
        state->graph = std::make_unique<Mlt::Tractor>(state->profile);
        // 明确的零值底轨控制所有空隙和末帧补零，不依赖引擎默认声音测试源。
        for (qsizetype index = -1; index < sequence.audioTracks.size(); ++index) {
            auto source = std::make_shared<TrackSource>(TrackSource{state->reader, cancelled, clock, static_cast<int>(index), {}});
            auto producer = trackProducer(state->profile, source, static_cast<int>(state->frames));
            checked(state->graph->set_track(*producer, static_cast<int>(index + 1)) == 0, QStringLiteral("无法建立实际声音轨。"));
            state->sources.push_back(source);
            if (index >= 0) {
                Mlt::Transition mix(state->profile, "mix");
                checked(mix.is_valid(), QStringLiteral("媒体混音模块不可用。"));
                mix.set("sum", 1); mix.set("start", 1.0); mix.set("always_active", 1);
                checked(mlt_field_plant_transition(mlt_tractor_field(state->graph->get_tractor()),
                    mix.get_transition(), 0, static_cast<int>(index + 1)) == 0, QStringLiteral("无法连接实际声音混合轨。"));
            }
        }
        checked(!cancelled->load(), QStringLiteral("序列声音图准备已取消。"));
        m_state = std::move(state); return true;
    } catch (const std::exception& exception) { if (error) *error = QString::fromUtf8(exception.what()); return false; }
}
bool SequenceMltAudioGraph::readFrame(qint64 position, SequenceAudioBlock* output, QString* error)
{
    static_assert(std::endian::native == std::endian::little);
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!m_state || !output || position < 0 || position >= m_state->frames)
        return fail(QStringLiteral("序列声音帧范围无效。"));
    auto& state = *m_state;
    if (state.finished) return fail(QStringLiteral("序列声音读取已结束，请创建新的播放会话。"));
    if (!state.error.isEmpty()) return fail(state.error);
    try {
        checked(!state.cancelled->load(), QStringLiteral("序列声音渲染已取消。"));
        checked(state.graph->seek(static_cast<int>(position)) == 0, QStringLiteral("序列声音定位失败。"));
        std::unique_ptr<Mlt::Frame> frame(state.graph->get_frame());
        checked(frame && frame->is_valid(), QStringLiteral("序列声音帧不可用。"));
        const auto sourceErrors = [&] { for (const auto& source : state.sources) checked(source->error.isEmpty(), source->error); };
        sourceErrors(); const FrameTime clock(state.snapshot->sequence.frameRate);
        SequenceAudioBlock result; result.firstSample = clock.sampleAt(position, 48000);
        result.sampleCount = clock.sampleAt(position + 1, 48000) - result.firstSample;
        auto format = mlt_audio_f32le; int frequency = 48000, channels = 2, count = static_cast<int>(result.sampleCount);
        const auto* samples = static_cast<const float*>(frame->get_audio(format, frequency, channels, count));
        sourceErrors();
        checked(samples && format == mlt_audio_f32le && frequency == 48000 && channels == 2 && count == result.sampleCount,
            QStringLiteral("媒体引擎返回的实际声音格式或帧采样数不符。"));
        for (int index = 0; index < count * 2; ++index) checked(std::isfinite(samples[index]), QStringLiteral("媒体混音含非有限采样。"));
        if (state.snapshot->sequence.channels == 1) {
            result.pcm.resize(count * sizeof(float));
            for (int index = 0; index < count; ++index) {
                // 混音完成后降为单声道。先升为 double 相加，避免有限 float 的中间加法溢出。
                const float mono = static_cast<float>((double(samples[index * 2]) + double(samples[index * 2 + 1])) * 0.5);
                qToLittleEndian<quint32>(std::bit_cast<quint32>(mono), result.pcm.data() + index * sizeof(float));
            }
        } else result.pcm = QByteArray(reinterpret_cast<const char*>(samples), count * 2 * sizeof(float));
        checked(!state.cancelled->load(), QStringLiteral("序列声音渲染已取消。"));
        *output = std::move(result); return true;
    } catch (const std::exception& exception) { state.error = QString::fromUtf8(exception.what()); return fail(state.error); }
}
bool SequenceMltAudioGraph::finish(QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!m_state || m_state->finished) return fail(QStringLiteral("序列声音图未准备或已经结束。"));
    auto& state = *m_state;
    state.finished = true;
    if (!state.error.isEmpty()) return fail(state.error);
    if (!verifySequenceRenderSources(*state.snapshot, *state.cancelled, &state.error)
        || (state.session && !state.session->verifySources(*state.cancelled, &state.error))) return fail(state.error);
    return true;
}
} // 命名空间 sceneforge::media
