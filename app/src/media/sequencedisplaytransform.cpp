#include "sequencedisplaytransform.h"
#include <QString>
#include <QStringList>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
extern "C" {
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavutil/opt.h>
}

namespace sceneforge::media {
namespace {
void checked(int result, const char* message)
{ if (result < 0) throw std::runtime_error(message); }
struct FrameDelete { void operator()(AVFrame* frame) const { av_frame_free(&frame); } };
using Frame = std::unique_ptr<AVFrame, FrameDelete>;
}
struct SequenceDisplayTransform::State {
    SequenceDisplayInput input;
    int outputWidth = 0, outputHeight = 0, fitWidth = 0, fitHeight = 0;
    AVFilterGraph* graph = nullptr;
    AVFilterContext* source = nullptr;
    AVFilterContext* sink = nullptr;
    QString chain;
    qint64 submitted = 0;
    ~State() { avfilter_graph_free(&graph); }
};
SequenceDisplayTransform::SequenceDisplayTransform(const SequenceDisplayInput& input, int outputWidth, int outputHeight, QSize canvasSize)
    : m_state(std::make_unique<State>())
{
    const bool sdr = input.matrix == 1 && input.primaries == 1 && input.transfer == 1;
    const bool hdr = input.matrix == 9 && input.primaries == 9 && (input.transfer == 16 || input.transfer == 18);
    if ((!sdr && !hdr) || input.width < 16 || input.height < 16 || input.width > 8192 || input.height > 8192
        || input.width % 2 || input.height % 2 || (input.range != 1 && input.range != 2)
        || input.chroma < 1 || input.chroma > 6 || input.aspectNumerator < 1 || input.aspectDenominator < 1
        || outputWidth < 1 || outputHeight < 1 || outputWidth > 8192 || outputHeight > 8192
        || qint64(outputWidth) * outputHeight > 16LL * 1024 * 1024)
        throw std::runtime_error("画面色彩、尺寸、采样位置或显示比例不受当前转换支持。");
    auto& state = *m_state; state.input = input; state.outputWidth = outputWidth; state.outputHeight = outputHeight;
    if (canvasSize == QSize{}) canvasSize = {outputWidth, outputHeight};
    if (canvasSize.width() < 1 || canvasSize.height() < 1 || canvasSize.width() > 8192 || canvasSize.height() > 8192)
        throw std::runtime_error("画面显示画布范围无效。");
    const double sourceAspect = double(input.width) * input.aspectNumerator / (double(input.height) * input.aspectDenominator);
    const double canvasAspect = double(canvasSize.width()) / canvasSize.height();
    // 在原版本的显示画幅内适配，再量化到预览像素；不能把取整后的栅格比例当成新画幅。
    if (sourceAspect >= canvasAspect) {
        state.fitWidth = outputWidth; state.fitHeight = int(std::clamp(std::lround(outputHeight * canvasAspect / sourceAspect), 1L, long(outputHeight)));
    } else {
        state.fitHeight = outputHeight; state.fitWidth = int(std::clamp(std::lround(outputWidth * sourceAspect / canvasAspect), 1L, long(outputWidth)));
    }
    state.graph = avfilter_graph_alloc(); if (!state.graph) throw std::bad_alloc();
    state.graph->nb_threads = 1;
    const auto arguments = QString("video_size=%1x%2:pix_fmt=yuv420p10le:time_base=1/1000:pixel_aspect=%3/%4:colorspace=%5:range=%6")
        .arg(input.width).arg(input.height).arg(input.aspectNumerator).arg(input.aspectDenominator).arg(input.matrix).arg(input.range);
    checked(avfilter_graph_create_filter(&state.source, avfilter_get_by_name("buffer"), "input", arguments.toUtf8().constData(), nullptr, state.graph), "无法创建画面转换输入。");
    state.sink = avfilter_graph_alloc_filter(state.graph, avfilter_get_by_name("buffersink"), "output");
    if (!state.sink) throw std::bad_alloc();
    const AVPixelFormat format = AV_PIX_FMT_GBRP16LE;
    checked(av_opt_set_array(state.sink, "pixel_formats", AV_OPT_SEARCH_CHILDREN, 0, 1, AV_OPT_TYPE_PIXEL_FMT, &format), "无法设置画面转换输出。");
    checked(avfilter_init_str(state.sink, nullptr), "无法初始化画面转换输出。");
    // 显式输入语义；纯色彩/空间处理不使用来源时间戳，不引入帧间状态。
    const QStringList chroma{"", "left", "center", "topleft", "top", "bottomleft", "bottom"};
    state.chain = QString("zscale=matrixin=%1:primariesin=%2:transferin=%3:rangein=%4:chromalin=%5:matrix=gbr:primaries=709:transfer=linear:range=full:npl=100:agamma=0,format=pix_fmts=gbrpf32le,")
        .arg(input.matrix).arg(input.primaries).arg(input.transfer).arg(input.range == 1 ? "limited" : "full").arg(chroma[input.chroma]);
    if (hdr) state.chain += "tonemap=tonemap=reinhard:param=0.5:desat=0:peak=10,";
    state.chain += QString("zscale=matrixin=gbr:primariesin=709:transferin=linear:rangein=full:matrix=gbr:primaries=709:transfer=iec61966-2-1:range=full:agamma=0:dither=none:w=%1:h=%2,format=pix_fmts=gbrp16le")
        .arg(state.fitWidth).arg(state.fitHeight);
    AVFilterInOut* outputs = avfilter_inout_alloc(); AVFilterInOut* inputs = avfilter_inout_alloc();
    if (!outputs || !inputs) { avfilter_inout_free(&outputs); avfilter_inout_free(&inputs); throw std::bad_alloc(); }
    outputs->name = av_strdup("in"); outputs->filter_ctx = state.source; outputs->pad_idx = 0;
    inputs->name = av_strdup("out"); inputs->filter_ctx = state.sink; inputs->pad_idx = 0;
    const int parsed = avfilter_graph_parse_ptr(state.graph, state.chain.toUtf8().constData(), &inputs, &outputs, nullptr);
    const bool complete = !inputs && !outputs;
    avfilter_inout_free(&inputs); avfilter_inout_free(&outputs);
    checked(parsed, "无法连接画面色彩转换。");
    if (!complete) throw std::runtime_error("画面色彩转换存在未连接的输入或输出。");
    checked(avfilter_graph_config(state.graph, nullptr), "无法配置画面色彩转换。");
}
SequenceDisplayTransform::~SequenceDisplayTransform() = default;
QString SequenceDisplayTransform::description() const { return m_state->chain; }
QRect SequenceDisplayTransform::contentArea() const
{
    const auto& state = *m_state;
    return {(state.outputWidth - state.fitWidth) / 2, (state.outputHeight - state.fitHeight) / 2, state.fitWidth, state.fitHeight};
}
QByteArray SequenceDisplayTransform::convert(const unsigned char* pixels)
{
    if (!pixels) throw std::runtime_error("缺少实际解码画面。");
    auto& state = *m_state; const auto& facts = state.input;
    Frame input(av_frame_alloc()), output(av_frame_alloc()); if (!input || !output) throw std::bad_alloc();
    input->width = facts.width; input->height = facts.height; input->format = AV_PIX_FMT_YUV420P10LE;
    input->pts = state.submitted++; input->sample_aspect_ratio = {facts.aspectNumerator, facts.aspectDenominator};
    input->colorspace = static_cast<AVColorSpace>(facts.matrix); input->color_primaries = static_cast<AVColorPrimaries>(facts.primaries);
    input->color_trc = static_cast<AVColorTransferCharacteristic>(facts.transfer); input->color_range = static_cast<AVColorRange>(facts.range);
    input->chroma_location = static_cast<AVChromaLocation>(facts.chroma);
    checked(av_frame_get_buffer(input.get(), 32), "无法分配颜色输入缓冲区。");
    qsizetype offset = 0;
    for (int plane = 0; plane < 3; ++plane) {
        const int width = facts.width / (plane ? 2 : 1), height = facts.height / (plane ? 2 : 1);
        for (int row = 0; row < height; ++row) std::memcpy(input->data[plane] + row * input->linesize[plane], pixels + offset + row * width * 2, width * 2);
        offset += qsizetype(width) * height * 2;
    }
    checked(av_buffersrc_add_frame_flags(state.source, input.get(), AV_BUFFERSRC_FLAG_KEEP_REF), "无法提交画面颜色转换。");
    checked(av_buffersink_get_frame(state.sink, output.get()), "未能取得实际转换画面。");
    if (output->format != AV_PIX_FMT_GBRP16LE || output->width != state.fitWidth || output->height != state.fitHeight
        || output->pts != input->pts || output->color_primaries != AVCOL_PRI_BT709
        || output->color_trc != AVCOL_TRC_IEC61966_2_1 || output->color_range != AVCOL_RANGE_JPEG)
        throw std::runtime_error("实际转换的画面范围、时间或色彩标签不符。");
    QByteArray result(qsizetype(state.outputWidth) * state.outputHeight * 8, '\0');
    for (qsizetype offset = 6; offset < result.size(); offset += 8) qToLittleEndian<quint16>(65535, result.data() + offset);
    const int left = (state.outputWidth - state.fitWidth) / 2, top = (state.outputHeight - state.fitHeight) / 2;
    for (int y = 0; y < state.fitHeight; ++y) for (int x = 0; x < state.fitWidth; ++x) {
        auto* target = result.data() + (qsizetype(y + top) * state.outputWidth + x + left) * 8;
        std::memcpy(target, output->data[2] + y * output->linesize[2] + x * 2, 2);
        std::memcpy(target + 2, output->data[0] + y * output->linesize[0] + x * 2, 2);
        std::memcpy(target + 4, output->data[1] + y * output->linesize[1] + x * 2, 2);
    }
    return result;
}
} // 命名空间 sceneforge::media
