#include "colordisplaytransform.h"

extern "C" {
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavutil/frame.h>
#include <libavutil/opt.h>
}

#include <cstring>
#include <stdexcept>

namespace sceneforge::probe {
namespace {

void checked(int result, const char *operation)
{
    if (result < 0) {
        char message[AV_ERROR_MAX_STRING_SIZE]{};
        av_strerror(result, message, sizeof(message));
        throw std::runtime_error(std::string(operation) + ": " + message);
    }
}

struct FrameDeleter {
    void operator()(AVFrame *frame) const { av_frame_free(&frame); }
};
using Frame = std::unique_ptr<AVFrame, FrameDeleter>;

} // 匿名命名空间

struct ColorDisplayTransform::State {
    ColorDisplayInput input;
    AVFilterGraph *graph = nullptr;
    AVFilterContext *source = nullptr;
    AVFilterContext *sink = nullptr;
    std::string chain;
    std::int64_t submitted = 0;
    ~State() { avfilter_graph_free(&graph); }
};

ColorDisplayTransform::ColorDisplayTransform(const ColorDisplayInput &input)
    : state_(std::make_unique<State>())
{
    const bool sdr = input.matrix == 1 && input.primaries == 1 && input.transfer == 1;
    const bool hdr = input.matrix == 9 && input.primaries == 9
        && (input.transfer == 16 || input.transfer == 18);
    if ((!sdr && !hdr) || input.width != 320 || input.height != 180)
        throw std::runtime_error("unsupported or unknown display color description");
    state_->input = input;
    state_->graph = avfilter_graph_alloc();
    if (!state_->graph)
        throw std::bad_alloc();
    state_->graph->nb_threads = 1;
    const std::string arguments = "video_size=320x180:pix_fmt=yuv420p10le:time_base=1/25:pixel_aspect=1/1:colorspace="
        + std::to_string(input.matrix) + ":range=1";
    checked(avfilter_graph_create_filter(&state_->source, avfilter_get_by_name("buffer"), "input",
                                        arguments.c_str(), nullptr, state_->graph), "create color source");
    state_->sink = avfilter_graph_alloc_filter(state_->graph, avfilter_get_by_name("buffersink"), "output");
    if (!state_->sink)
        throw std::bad_alloc();
    const AVPixelFormat outputFormat = AV_PIX_FMT_GBRP16LE;
    checked(av_opt_set_array(state_->sink, "pixel_formats", AV_OPT_SEARCH_CHILDREN, 0, 1,
                             AV_OPT_TYPE_PIXEL_FMT, &outputFormat), "set output pixel format");
    checked(avfilter_init_str(state_->sink, nullptr), "initialize color sink");
    // 线性 RGB 必须保留浮点过白值，不能在单独 MLT 滤镜之间量化回整数。
    state_->chain = "zscale=matrixin=" + std::to_string(input.matrix)
        + ":primariesin=" + std::to_string(input.primaries) + ":transferin=" + std::to_string(input.transfer)
        + ":rangein=limited:chromalin=left:matrix=gbr:primaries=709:transfer=linear:range=full:npl=100:agamma=0,"
          "format=pix_fmts=gbrpf32le,";
    if (hdr)
        state_->chain += "tonemap=tonemap=reinhard:param=0.5:desat=0:peak=10,";
    state_->chain += "zscale=matrixin=gbr:primariesin=709:transferin=linear:rangein=full:"
                     "matrix=gbr:primaries=709:transfer=iec61966-2-1:range=full:agamma=0:dither=none,"
                     "format=pix_fmts=gbrp16le";
    AVFilterInOut *outputs = avfilter_inout_alloc();
    AVFilterInOut *inputs = avfilter_inout_alloc();
    if (!outputs || !inputs) {
        avfilter_inout_free(&outputs);
        avfilter_inout_free(&inputs);
        throw std::bad_alloc();
    }
    outputs->name = av_strdup("in");
    outputs->filter_ctx = state_->source;
    outputs->pad_idx = 0;
    inputs->name = av_strdup("out");
    inputs->filter_ctx = state_->sink;
    inputs->pad_idx = 0;
    const int parsed = avfilter_graph_parse_ptr(state_->graph, state_->chain.c_str(), &inputs, &outputs, nullptr);
    const bool complete = !inputs && !outputs;
    avfilter_inout_free(&inputs);
    avfilter_inout_free(&outputs);
    checked(parsed, "parse color chain");
    if (!complete)
        throw std::runtime_error("unconnected color filter graph");
    checked(avfilter_graph_config(state_->graph, nullptr), "configure color chain");
}

ColorDisplayTransform::~ColorDisplayTransform() = default;

std::vector<std::uint16_t> ColorDisplayTransform::convert(const std::uint8_t *pixels, int position)
{
    if (!pixels || position < 0 || position >= 12)
        throw std::runtime_error("invalid color source frame");
    Frame input(av_frame_alloc()), output(av_frame_alloc());
    if (!input || !output)
        throw std::bad_alloc();
    input->width = 320;
    input->height = 180;
    input->format = AV_PIX_FMT_YUV420P10LE;
    // 帧身份留在 MLT；滤镜内部使用单调序号，禁止时间类滤镜参与此纯色彩转换。
    input->pts = state_->submitted++;
    input->colorspace = static_cast<AVColorSpace>(state_->input.matrix);
    input->color_primaries = static_cast<AVColorPrimaries>(state_->input.primaries);
    input->color_trc = static_cast<AVColorTransferCharacteristic>(state_->input.transfer);
    input->color_range = AVCOL_RANGE_MPEG;
    input->chroma_location = AVCHROMA_LOC_LEFT;
    checked(av_frame_get_buffer(input.get(), 32), "allocate input color frame");
    std::size_t offset = 0;
    for (int plane = 0; plane < 3; ++plane) {
        const int width = plane == 0 ? 320 : 160;
        const int height = plane == 0 ? 180 : 90;
        for (int row = 0; row < height; ++row)
            std::memcpy(input->data[plane] + row * input->linesize[plane],
                        pixels + offset + row * width * 2, width * 2);
        offset += width * height * 2;
    }
    checked(av_buffersrc_add_frame_flags(state_->source, input.get(), AV_BUFFERSRC_FLAG_KEEP_REF),
            "submit color frame");
    checked(av_buffersink_get_frame(state_->sink, output.get()), "read converted color frame");
    if (output->format != AV_PIX_FMT_GBRP16LE || output->width != 320 || output->height != 180
        || output->pts != input->pts || output->color_primaries != AVCOL_PRI_BT709
        || output->color_trc != AVCOL_TRC_IEC61966_2_1 || output->color_range != AVCOL_RANGE_JPEG)
        throw std::runtime_error("converted color frame format/timestamp/tags mismatch");
    std::vector<std::uint16_t> result(320 * 180 * 4);
    for (int y = 0; y < 180; ++y) {
        const auto *g = reinterpret_cast<const std::uint16_t *>(output->data[0] + y * output->linesize[0]);
        const auto *b = reinterpret_cast<const std::uint16_t *>(output->data[1] + y * output->linesize[1]);
        const auto *r = reinterpret_cast<const std::uint16_t *>(output->data[2] + y * output->linesize[2]);
        for (int x = 0; x < 320; ++x) {
            const int index = (y * 320 + x) * 4;
            result[index] = r[x];
            result[index + 1] = g[x];
            result[index + 2] = b[x];
            result[index + 3] = 65535;
        }
    }
    return result;
}

std::string ColorDisplayTransform::description() const { return state_->chain; }

} // 命名空间 sceneforge::probe
