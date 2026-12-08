#include "displayscopescontroller.h"
#include <QColorSpace>

namespace sceneforge::media {
void DisplayScopesMailbox::clear() { QMutexLocker lock(&m_mutex); m_revision = 0; m_frame = {}; m_plots = {}; }
void DisplayScopesMailbox::publish(quint64 revision, const QImage& frame, const DisplayScopesPlots& plots)
{ QMutexLocker lock(&m_mutex); m_revision = revision; m_frame = frame; m_plots = plots; }
QImage DisplayScopesMailbox::image(quint64 revision, const QString& kind) const
{
    QMutexLocker lock(&m_mutex);
    if (!revision || revision != m_revision) return {};
    return kind == "frame" ? m_frame : kind == "histogram" ? m_plots.histogram : kind == "waveform" ? m_plots.waveform : QImage{};
}
struct DisplayScopesController::Result {
    quint64 revision = 0;
    bool success = false;
    QImage frame;
    DisplayScopes scopes;
    DisplayScopesPlots plots;
    QString error;
};
DisplayScopesController::DisplayScopesController(QObject* parent) : QObject(parent) {}
DisplayScopesController::~DisplayScopesController()
{
    if (m_thread) { m_cancelled->store(true); m_thread->disconnect(this); m_thread->wait(); delete m_thread; }
}
void DisplayScopesController::invalidate()
{
    ++m_revision; m_ready = false; m_pixels = 0; m_images->clear();
    if (m_cancelled) m_cancelled->store(true);
    m_message = !m_enabled ? QStringLiteral("画面分析已关闭。") : m_frame.image.isNull()
        ? QStringLiteral("等待预览画面。") : QStringLiteral("正在分析当前画面；可暂停后逐帧核对。");
}
void DisplayScopesController::setEnabled(bool enabled)
{
    if (m_enabled == enabled) return;
    m_enabled = enabled; invalidate(); emit changed(); start();
}
void DisplayScopesController::setFrame(const PreviewFrameState& frame)
{
    if (frame.revision == m_frame.revision) return;
    // 播放时钟会反复发布同一 QImage；分析只随实际画面／帧身份变化，暂停不能不断清空图表。
    const bool samePicture = frame.videoFrame == m_frame.videoFrame && frame.gap == m_frame.gap
        && frame.image.cacheKey() == m_frame.image.cacheKey() && frame.image.colorSpace() == m_frame.image.colorSpace();
    m_frame = frame;
    if (samePicture) return;
    invalidate(); emit changed(); start();
}
void DisplayScopesController::start()
{
    if (m_thread || !m_enabled || m_frame.image.isNull()) return;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<Result>();
    m_result->revision = m_revision; m_result->frame = m_frame.image;
    m_thread = QThread::create([result = m_result, cancelled = m_cancelled] {
        // 播放邮箱是 SDR 显示图；提升存储精度不增加原始精度，不重新应用色彩转换。
        auto image = result->frame;
        if (image.width() > 8192 || image.height() > 8192 || qint64(image.width()) * image.height() > 16LL * 1024 * 1024) {
            result->error = QStringLiteral("预览分析画面超过尺寸上限。"); return;
        }
        if (image.format() != QImage::Format_RGBA64) image = image.convertToFormat(QImage::Format_RGBA64);
        result->success = analyzeDisplayScopes(image, 256, &result->scopes, &result->error, cancelled.get())
            && !cancelled->load() && drawDisplayScopes(result->scopes, &result->plots, &result->error);
    });
    connect(m_thread, &QThread::finished, this, &DisplayScopesController::finish); m_thread->start();
}
void DisplayScopesController::finish()
{
    m_thread->wait(); delete m_thread; m_thread = nullptr;
    const auto result = std::move(m_result); const bool current = result->revision == m_revision && m_enabled;
    m_cancelled.reset();
    if (current) {
        m_ready = result->success;
        if (m_ready) {
            m_pixels = result->scopes.pixels; m_images->publish(m_revision, result->frame, result->plots);
            m_message = QStringLiteral("分析第 %1 帧的 %2 个预览像素；RGB／亮度直方图和亮度波形来自同一显示画面。")
                .arg(m_frame.videoFrame).arg(m_pixels);
            const auto& histogram = result->scopes.histogram[3];
            int low = 0, high = 255;
            while (low < 255 && !histogram[size_t(low)]) ++low;
            while (high > 0 && !histogram[size_t(high)]) --high;
            // 与图表共用 256 桶计数；提供可读数值，不把端点桶解释为已经过曝或欠曝。
            m_message += QStringLiteral(" 显示亮度范围 %1–%2；0 级像素 %3%，255 级像素 %4%。")
                .arg(low).arg(high).arg(100. * double(histogram[0]) / double(m_pixels), 0, 'f', 2)
                .arg(100. * double(histogram[255]) / double(m_pixels), 0, 'f', 2);
        } else m_message = result->error;
        emit changed();
    } else start(); // 只保留最新等待帧，慢分析不会积压整个播放区间。
}
}
