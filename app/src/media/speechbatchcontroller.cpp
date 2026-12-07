#include "speechbatchcontroller.h"
#include "../project/projectcontroller.h"
#include <QTimer>
#include <algorithm>

namespace sceneforge::media {
SpeechBatchController::SpeechBatchController(project::ProjectController* projects, SpeechGenerationController* catalogue, QObject* parent)
    : QObject(parent), m_projects(projects), m_catalogue(catalogue) {}
SpeechBatchController::~SpeechBatchController()
{
    // 先断开回调，再让子控制器取消并等待自己的线程，避免析构时访问正在销毁的行。
    for (auto& item : m_rows) disconnect(item.controller.get(), nullptr, this, nullptr);
    m_rows.clear();
}
bool SpeechBatchController::busy() const
{
    return m_running || std::any_of(m_rows.cbegin(), m_rows.cend(), [](const auto& item) { return item.controller->busy(); });
}
SpeechBatchController::Row* SpeechBatchController::row(int index)
{ return index < 0 || index >= int(m_rows.size()) ? nullptr : &m_rows[size_t(index)]; }
QVariantList SpeechBatchController::rows() const
{
    QVariantList result;
    for (const auto& item : m_rows) {
        const auto* controller = item.controller.get();
        result.append(QVariantMap{{"input", item.input}, {"status", item.completed ? "completed" : item.queued ? "queued" : controller->status()},
            {"message", controller->message()}, {"previewReady", controller->previewReady()}, {"previewInfo", controller->previewInfo()},
            {"attempted", item.attempted}, {"completed", item.completed}});
    }
    return result;
}
bool SpeechBatchController::prepare(const QString& kind, const QString& character, const QString& language, int first, int count)
{
    if (busy() || !QStringList{"character", "narration"}.contains(kind) || language.trimmed().isEmpty()
        || (kind == "character") != !character.isEmpty() || first < 0 || count < 1 || count > 20) return false;
    if (std::any_of(m_rows.cbegin(), m_rows.cend(), [](const auto& item) { return item.controller->previewReady(); })) {
        m_message = QStringLiteral("请先保留或放弃现有批次预览，再更换范围。"); emit changed(); return false;
    }
    QStringList lines;
    for (const auto& value : m_projects->dialogueLines()) {
        const auto line = value.toMap();
        if (line.value("speakerKind") == kind && line.value("characterId") == character
            && line.value("language").toString().trimmed().compare(language.trimmed(), Qt::CaseInsensitive) == 0)
            lines.append(line.value("id").toString());
    }
    if (first >= lines.size()) {
        m_message = QStringLiteral("所选角色／旁白和语言没有该起点的对白，请核对范围。"); emit changed(); return false;
    }
    lines = lines.mid(first, count);
    // 前一个批次没有待保留结果时才释放行，不因一次无效范围选择丢失现有预览。
    for (auto& item : m_rows) disconnect(item.controller.get(), nullptr, this, nullptr);
    m_rows.clear(); m_discarding = false;
    for (const auto& line : lines) {
        auto controller = std::make_unique<SpeechGenerationController>(m_projects);
        if (!controller->prepare(line)) { m_rows.clear(); m_message = controller->message(); emit changed(); return false; }
        auto input = controller->request().value("input").toMap();
        m_rows.push_back({std::move(controller), input});
    }
    for (auto& item : m_rows) connect(item.controller.get(), &SpeechGenerationController::changed, this, [this] {
        emit changed(); QTimer::singleShot(0, this, &SpeechBatchController::advance);
    });
    m_message = QStringLiteral("已列出 %1 句完整台词。请核对范围、语言、声音和不支持的要求；生成只创建预览。").arg(lines.size());
    emit changed(); return true;
}
bool SpeechBatchController::schedule(const QList<int>& indices, const QString& voiceId, int rate, bool confirmed)
{
    if (busy() || !confirmed || indices.isEmpty() || voiceId.isEmpty() || rate < -10 || rate > 10) return false;
    for (const auto index : indices) {
        const auto* item = row(index);
        if (!item || item->completed || item->controller->previewReady()) return false;
    }
    m_voice = m_catalogue->voiceIdentity(voiceId);
    if (m_voice.id.isEmpty()) { m_message = QStringLiteral("请先刷新并选择可用的本机声音。"); emit changed(); return false; }
    m_rate = rate; m_running = true; m_discarding = false;
    for (const auto index : indices) row(index)->queued = true;
    m_message = QStringLiteral("正在逐句生成；取消会停止后续句，已完成的预览仍可逐项保留。");
    next(); return true;
}
bool SpeechBatchController::generate(const QString& voiceId, int rate, bool confirmed)
{
    QList<int> indices;
    for (int i = 0; i < int(m_rows.size()); ++i) if (!m_rows[size_t(i)].attempted) indices.append(i);
    return schedule(indices, voiceId, rate, confirmed);
}
bool SpeechBatchController::retry(int index, const QString& voiceId, int rate, bool confirmed)
{ return schedule({index}, voiceId, rate, confirmed); }
void SpeechBatchController::next()
{
    if (!m_running) return;
    m_active = -1;
    for (int i = 0; i < int(m_rows.size()); ++i) if (m_rows[size_t(i)].queued) { m_active = i; break; }
    if (m_active < 0) { m_running = false; m_message = QStringLiteral("本批生成结束，请逐句检查结果；失败项可独立重试，预览需显式保留。"); emit changed(); return; }
    auto& item = m_rows[size_t(m_active)]; item.queued = false; item.attempted = true; m_refreshing = true;
    if (!item.controller->refreshVoices()) { m_refreshing = false; QTimer::singleShot(0, this, &SpeechBatchController::next); }
    emit changed();
}
void SpeechBatchController::advance()
{
    if (m_discarding) {
        if (busy()) return;
        for (auto& item : m_rows) disconnect(item.controller.get(), nullptr, this, nullptr);
        m_rows.clear(); m_discarding = false; emit changed(); return;
    }
    if (!m_running) { emit changed(); return; }
    auto* item = row(m_active);
    if (!item || item->controller->busy()) return;
    if (m_refreshing) {
        m_refreshing = false;
        if (item->controller->status() == "configured" && item->controller->generateConfirmedVoice(m_voice, m_rate, true)) return;
    }
    qint64 bytes = 0;
    for (const auto& entry : m_rows) bytes += entry.controller->previewInfo().value("bytes").toLongLong();
    if (bytes > 128LL * 1024 * 1024) {
        item->controller->discard(); cancel(); m_message = QStringLiteral("批次预览超过 128 MiB，当前结果已放弃；此前预览仍可保留，整理后可逐项重试。"); emit changed(); return;
    }
    // 离开当前行后再启动下一句；不会自动采用或写入作品候选。
    next();
}
bool SpeechBatchController::preview(int index)
{
    auto* item = row(index); return !busy() && item && item->controller->preview();
}
bool SpeechBatchController::retain(int index, const QString& title)
{
    auto* item = row(index);
    if (busy() || !item || item->completed || !item->controller->retain(title)) return false;
    // 成功状态只能在实际持久化完成后标记。
    auto* controller = item->controller.get();
    const auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(controller, &SpeechGenerationController::changed, this, [this, controller, connection] {
        if (controller->busy()) return;
        for (auto& entry : m_rows) if (entry.controller.get() == controller && controller->status() == "completed") entry.completed = true;
        disconnect(*connection); emit changed();
    });
    return true;
}
void SpeechBatchController::discardRow(int index)
{ if (!busy()) { if (auto* item = row(index); item && !item->completed) item->controller->discard(); emit changed(); } }
void SpeechBatchController::cancel()
{
    m_running = false;
    for (auto& item : m_rows) { item.queued = false; item.controller->cancel(); }
    m_message = QStringLiteral("批次已停止；已完成的预览保留，可继续试听、保留或逐项重试。"); emit changed();
}
void SpeechBatchController::discard()
{
    cancel(); m_discarding = true;
    for (auto& item : m_rows) item.controller->discard();
    QTimer::singleShot(0, this, &SpeechBatchController::advance);
}
}
