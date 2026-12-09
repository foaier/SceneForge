#include "avprobeinput.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <limits>
#include <vector>
extern "C" {
#include <libavutil/mem.h>
}

namespace sceneforge::media {
void requireProbe(bool condition, const QString& message)
{ if (!condition) throw std::runtime_error(message.toUtf8().toStdString()); }
void checkProbeCode(int code, const QString& operation)
{
    if (code >= 0) return;
    char text[AV_ERROR_MAX_STRING_SIZE]{}; av_strerror(code, text, sizeof(text));
    requireProbe(false, operation + QStringLiteral("：") + QString::fromUtf8(text));
}
AvProbeInput::AvProbeInput(const DecodedProbeRequest& request, const std::atomic_bool& cancelled)
    : m_request(request), m_cancelled(cancelled), m_file(request.path)
{ m_clock.start(); }
AvProbeInput::~AvProbeInput()
{
    avformat_close_input(&m_context);
    if (m_io) av_freep(&m_io->buffer);
    avio_context_free(&m_io);
}
bool AvProbeInput::stopped() const
{ return m_cancelled.load() || m_clock.elapsed() >= m_request.timeoutMilliseconds; }
void AvProbeInput::checkStop() const
{
    requireProbe(!m_cancelled.load(), QStringLiteral("媒体探测已取消。"));
    requireProbe(m_clock.elapsed() < m_request.timeoutMilliseconds, QStringLiteral("媒体探测超时，未保留部分结果。"));
}
void AvProbeInput::verifyFile()
{
    const auto verify = [&](QFile& file) {
        checkStop(); const auto position = file.pos();
        requireProbe(file.isOpen() && file.size() == m_request.fileSize && file.seek(0), QStringLiteral("探测原件缺失或长度已变化。"));
        QCryptographicHash hash(QCryptographicHash::Sha256); qint64 size = 0;
        while (!file.atEnd()) {
            checkStop(); const auto block = file.read(1024 * 1024);
            requireProbe(!block.isEmpty() && size + block.size() <= m_request.fileSize, QStringLiteral("原件读取失败或长度已变化。"));
            hash.addData(block); size += block.size();
        }
        requireProbe(size == m_request.fileSize && QString::fromLatin1(hash.result().toHex()) == m_request.sha256
            && file.seek(position), QStringLiteral("探测原件摘要不一致，未采用结果。"));
    };
    verify(m_file);
    // 除同一解码句柄外再检查路径，拒绝探测过程中原件被重命名或替换。
    QFile current(m_request.path);
    requireProbe(current.open(QIODevice::ReadOnly), QStringLiteral("探测期间原件路径已失效。"));
    verify(current);
}
void AvProbeInput::open()
{
    requireProbe(m_request.timeoutMilliseconds > 0 && m_request.timeoutMilliseconds <= maximumMediaWorkerTimeoutMilliseconds
        && m_request.fileSize > 0 && m_request.fileSize <= 8LL * 1024 * 1024 * 1024
        && m_request.streamIndex >= 0 && m_request.streamIndex <= 255 && m_request.sha256.size() == 64
        && std::all_of(m_request.sha256.cbegin(), m_request.sha256.cend(), [](QChar c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }), QStringLiteral("媒体探测请求或资源限额无效。"));
    const QFileInfo info(m_request.path);
    requireProbe(info.isAbsolute() && info.isFile() && !info.isSymLink() && !info.isJunction()
        && QDir::cleanPath(info.absoluteFilePath()).compare(info.canonicalFilePath(), Qt::CaseInsensitive) == 0
        && !QDir::fromNativeSeparators(m_request.path).startsWith("//"), QStringLiteral("探测输入须为本机普通文件。"));
    requireProbe(m_file.open(QIODevice::ReadOnly) && m_file.size() == m_request.fileSize, QStringLiteral("无法打开探测原件。"));
    verifyFile();
    auto* buffer = static_cast<unsigned char*>(av_malloc(64 * 1024));
    requireProbe(buffer != nullptr, QStringLiteral("无法分配媒体读取缓冲区。"));
    m_io = avio_alloc_context(buffer, 64 * 1024, 0, this, &read, nullptr, &seek);
    if (!m_io) { av_free(buffer); requireProbe(false, QStringLiteral("无法创建媒体读取上下文。")); }
    m_context = avformat_alloc_context();
    requireProbe(m_context != nullptr, QStringLiteral("无法创建媒体探测上下文。"));
    m_context->pb = m_io; m_context->flags |= AVFMT_FLAG_CUSTOM_IO;
    m_context->interrupt_callback = {&interrupt, this};
    m_context->max_streams = 256;
    m_context->probesize = 8 * 1024 * 1024;
    m_context->max_analyze_duration = 5 * AV_TIME_BASE;
    m_context->io_open = [](AVFormatContext*, AVIOContext**, const char*, int, AVDictionary**) { return AVERROR(EACCES); };
    AVDictionary* options = nullptr;
    av_dict_set(&options, "format_whitelist", "mov,matroska,webm,mp3,aac,wav", 0);
    av_dict_set(&options, "protocol_whitelist", "", 0);
    const int opened = avformat_open_input(&m_context, nullptr, nullptr, &options);
    av_dict_free(&options);
    checkStop(); checkProbeCode(opened, QStringLiteral("无法识别媒体容器"));
    // 头部分析同样禁止使用自动线程数，避免多流输入先于显式解码耗尽资源。
    std::vector<AVDictionary*> streamOptions(m_context->nb_streams, nullptr);
    for (auto& option : streamOptions) {
        av_dict_set(&option, "threads", "2", 0);
        av_dict_set(&option, "max_pixels", "35389440", 0);
    }
    const int inspected = avformat_find_stream_info(m_context, streamOptions.data());
    for (auto& option : streamOptions) av_dict_free(&option);
    checkProbeCode(inspected, QStringLiteral("无法读取媒体流信息"));
    checkStop();
}
int AvProbeInput::read(void* opaque, uint8_t* data, int count)
{
    auto& input = *static_cast<AvProbeInput*>(opaque);
    if (input.stopped()) return AVERROR_EXIT;
    const auto read = input.m_file.read(reinterpret_cast<char*>(data), count);
    return read < 0 ? AVERROR(EIO) : read == 0 ? AVERROR_EOF : static_cast<int>(read);
}
int64_t AvProbeInput::seek(void* opaque, int64_t offset, int origin)
{
    auto& input = *static_cast<AvProbeInput*>(opaque);
    if (input.stopped()) return AVERROR_EXIT;
    if (origin == AVSEEK_SIZE) return input.m_file.size();
    origin &= ~AVSEEK_FORCE;
    const qint64 base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? input.m_file.pos()
        : origin == SEEK_END ? input.m_file.size() : -1;
    if (base < 0 || offset < -base || offset > std::numeric_limits<qint64>::max() - base) return AVERROR(EINVAL);
    const qint64 position = base + offset;
    if (position > input.m_request.fileSize || !input.m_file.seek(position)) return AVERROR(EINVAL);
    return position;
}
int AvProbeInput::interrupt(void* opaque) { return static_cast<AvProbeInput*>(opaque)->stopped(); }
} // 命名空间 sceneforge::media
