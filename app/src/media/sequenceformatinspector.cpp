#include "sequenceformatinspector.h"
#include "sequenceformatsources.h"
#include "../project/projectcontroller.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>

namespace sceneforge::media {
SequenceFormatInspector::SequenceFormatInspector(project::ProjectController* projects, QObject* parent, QString workerPath)
    : QObject(parent), m_projects(projects), m_worker(workerPath.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath()).filePath("media-probe/SceneForgeMediaProbeWorker.exe") : std::move(workerPath))
{
    connect(projects, &project::ProjectController::draftChanged, this, &SequenceFormatInspector::invalidate);
    connect(projects, &project::ProjectController::projectChanged, this, &SequenceFormatInspector::invalidate);
    connect(projects, &project::ProjectController::episodeChanged, this, &SequenceFormatInspector::invalidate);
    connect(this, &SequenceFormatInspector::progressRequested, this, [this](int done, int total) {
        if (busy() && !m_cancelled->load()) { m_message = QStringLiteral("已核验 %1/%2 个媒体流…").arg(done).arg(total); emit changed(); }
    }, Qt::QueuedConnection);
}
SequenceFormatInspector::~SequenceFormatInspector()
{
    if (m_thread) { m_cancelled->store(true); m_thread->wait(); delete m_thread; m_projects->endAudioIo(); }
}
bool SequenceFormatInspector::start(const QVariantMap& baseline, const QVariantMap& values)
{
    if (busy()) return false;
    reset();
    const auto fail = [&](const QString& text) { m_status = "failed"; m_message = text; emit changed(); return false; };
    const auto preview = m_projects->previewEditSequenceFormat(baseline, values);
    if (!preview.value("ready").toBool()) return fail(preview.value("error").toString());
    project::ProjectInfo info; project::ProjectDraft draft; QString error;
    if (!m_projects->captureEditSequence(baseline, &info, &draft, &error)) return fail(error);
    if (!m_projects->beginAudioIo()) return fail(m_projects->errorMessage());
    const auto target = preview.value("target").toMap();
    const project::SequenceFormat format{target.value("width").toInt(), target.value("height").toInt(), target.value("channels").toInt(),
        {target.value("rateNumerator").toInt(), target.value("rateDenominator").toInt()}};
    m_baseline = baseline; m_invalidated = false; m_discarded = false;
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_result = std::make_shared<Result>();
    m_thread = QThread::create([this, info, draft, format, version = baseline.value("sequence").toMap().value("versionId").toString(),
        worker = m_worker, cancelled = m_cancelled, result = m_result] {
        try {
            SequenceAssetSnapshot snapshot; SequenceDecodedMedia decoded;
            if (!snapshot.prepare(info, draft, version, *cancelled, &result->error)
                || !probeSequenceMedia(snapshot, worker, *cancelled, &decoded, &result->error, 180000,
                    [this](int done, int total) { emit progressRequested(done, total); })) return;
            if (!describeSequenceFormatSources(snapshot.plan(), decoded, format, &result->rows, &result->error)) return;
            if (!describeSequenceImageSources(snapshot, format, *cancelled, &result->rows, &result->error)) return;
            result->success = snapshot.verifyOriginals(*cancelled, &result->error) && !cancelled->load();
        } catch (...) { result->error = QStringLiteral("规格核验异常，未修改素材或作品。未完成的属性不能视为已知。" ); }
    });
    connect(m_thread, &QThread::finished, this, &SequenceFormatInspector::finish);
    m_status = "checking"; m_message = QStringLiteral("正在核验实际素材规格；可取消，作品保持不变。" );
    m_thread->start(); emit changed(); return true;
}
void SequenceFormatInspector::cancel()
{
    if (!busy()) return;
    m_cancelled->store(true); m_message = QStringLiteral("正在取消规格核验…"); emit changed();
}
void SequenceFormatInspector::reset()
{
    if (busy()) { m_discarded = true; cancel(); }
    else { m_baseline.clear(); m_status = "idle"; m_message.clear(); }
    m_rows.clear(); m_checkedAt.clear(); emit changed();
}
void SequenceFormatInspector::invalidate()
{
    if (m_baseline.isEmpty() || m_invalidated) return;
    project::ProjectInfo info; project::ProjectDraft draft;
    if (m_projects->captureEditSequence(m_baseline, &info, &draft, nullptr)) return;
    m_invalidated = true; m_rows.clear(); m_checkedAt.clear();
    if (busy()) cancel();
    else { m_status = "stale"; m_message = QStringLiteral("作品已变化，请重新核验素材规格。" ); emit changed(); }
}
void SequenceFormatInspector::finish()
{
    invalidate(); m_thread->deleteLater(); m_thread = nullptr; m_projects->endAudioIo();
    if (m_discarded) { m_status = "idle"; m_message.clear(); m_baseline.clear(); }
    else if (m_invalidated) { m_status = "stale"; m_message = QStringLiteral("作品已变化，旧核验结果已丢弃。" ); }
    else if (m_cancelled->load()) { m_status = "cancelled"; m_message = QStringLiteral("已取消核验。未完成的属性仍为未知。" ); }
    else if (!m_result->success) { m_status = "failed"; m_message = m_result->error; }
    else {
        m_rows = m_result->rows; m_status = "completed";
        m_checkedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        m_message = m_rows.isEmpty() ? QStringLiteral("此版本没有画面或声音片段。" )
            : QStringLiteral("已核验并对照 %1 个片段。外部文件变化后请重新核验；这不是成片输出验收。" ).arg(m_rows.size());
    }
    emit changed();
}
} // 命名空间 sceneforge::media
