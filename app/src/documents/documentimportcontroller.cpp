#include "documentimportcontroller.h"
#include "importdraftstore.h"
#include "../project/projectcontroller.h"
#include "../project/scriptcatalog.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

namespace sceneforge::documents {
namespace {
QString warningText(const QString& code)
{
    if (code == QStringLiteral("fountain_subset")) return QStringLiteral("Fountain 基础语法仅生成类型建议，须逐段核对；空行版式不保留。标题页、大纲、注释及删稿默认排除，原文仍可查看；不提供完整语法/编辑器兼容保证。");
    if (code == QStringLiteral("fdx_subset")) return QStringLiteral("FDX 仅转换基础场景、动作、角色、对白、括号与转场。双人对白展开，场号、修订、样式及其他扩展不无损保留；标题页、备注和设置默认排除，逐项说明可查看，原件保留。需核对后采用。");
    if (code == QStringLiteral("fountain_review")) return QStringLiteral("存在不能无损转换的结构，每段显示具体说明；可编辑、拆分或排除后再确认。");
    if (code == QStringLiteral("fountain_unclosed_comment")) return QStringLiteral("注释或删稿标记未闭合，其后的混合文字已保留并默认排除，请对照原件整理。");
    if (code == QStringLiteral("pdf_no_text")) return QStringLiteral("部分页面未提取到文字，请人工整理；当前不提供 OCR。");
    if (code == QStringLiteral("pdf_unmapped_characters")) return QStringLiteral("部分字符无法映射，已用替代符标记，请对照原件校正。");
    if (code == QStringLiteral("pdf_reading_order")) return QStringLiteral("PDF 的换行、阅读顺序和页眉页脚可能混入正文，请逐页校正。");
    if (code == QStringLiteral("revisions_not_accepted")) return QStringLiteral("文档含修订。插入、删除文字均已标明，请手工决定保留内容，不会自动接受修订。");
    if (code == QStringLiteral("field_instruction_not_evaluated")) return QStringLiteral("文档含字段指令，已标明且不会执行，请检查显示结果。");
    if (code == QStringLiteral("table_layout_requires_review")) return QStringLiteral("表格按段落顺序提取，表格版式需要人工整理。");
    if (code == QStringLiteral("columns_require_review")) return QStringLiteral("多栏排版可能影响阅读顺序，请核对。");
    if (code == QStringLiteral("header_footer_not_in_body")) return QStringLiteral("页眉页脚保留在原件中，未加入候选正文。");
    if (code == QStringLiteral("external_relationship_not_fetched")) return QStringLiteral("仅保留链接的显示文字，不访问外部链接。");
    if (code == QStringLiteral("style_ids_are_not_script_roles")) return QStringLiteral("文档样式不等同于剧本类型，所有段落均需校正为角色、对白或其他类型。");
    if (code == QStringLiteral("unhandled_parts_preserved_in_original")) return QStringLiteral("版式、图片、批注及其他未转换内容保留在原件中。");
    return QStringLiteral("存在未转换的文档结构，请对照原件检查；详细结构标识保存在导入记录中。");
}

QString readError(const QString& code)
{
    if (code.contains(QStringLiteral("limit"))) return QStringLiteral("文档超过当前读取或校正限额，请拆分文件后重试。原文件保持不变。");
    if (code == QStringLiteral("encrypted")) return QStringLiteral("暂不支持加密或受保护的文档，请选择可读取的副本。");
    return QStringLiteral("文档损坏、结构不受支持或无法读取（%1）。原文件和已有剧本保持不变。").arg(code);
}
}

DocumentImportController::DocumentImportController(project::ProjectController* project, QObject* parent,
                                                   const QString& workerPath, int timeoutMs)
    : QObject(parent), m_project(project), m_workerPath(workerPath), m_timeoutMs(timeoutMs)
{
    if (m_workerPath.isEmpty()) {
        m_workerPath = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("SceneForgeDocumentWorker"));
#ifdef Q_OS_WIN
        m_workerPath += QStringLiteral(".exe");
#endif
    }
    // 解析器诊断不进入应用日志；读取结果通过私有临时文件传递。
    m_worker.setStandardOutputFile(QProcess::nullDevice());
    m_worker.setStandardErrorFile(QProcess::nullDevice());
    m_timeout.setSingleShot(true);
    connect(&m_worker, &QProcess::finished, this, &DocumentImportController::finish);
    connect(&m_worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (m_state == QStringLiteral("reading") && error == QProcess::FailedToStart)
            fail(QStringLiteral("无法启动文档读取组件，请检查安装是否完整。"));
    });
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_state != QStringLiteral("reading")) return;
        fail(QStringLiteral("文档读取超时，已停止读取；可拆分文档后重试。"));
        m_worker.kill();
    });
    m_draftSaveTimer.setSingleShot(true);
    m_draftSaveTimer.setInterval(250);
    connect(&m_draftSaveTimer, &QTimer::timeout, this, [this] { saveDraft(); });
    connect(&m_review, &ImportReviewModel::reviewChanged, this, [this] {
        m_acknowledged = false;
        scheduleSave();
        emit changed();
    });
    connect(m_project, &project::ProjectController::libraryChanged, this, [this] {
        if (m_library != m_project->libraryRoot() && m_state == QStringLiteral("review")) suspend();
        emit draftsChanged();
    });
    connect(m_project, &project::ProjectController::projectChanged, this, [this] {
        if (!m_input.newProject && m_project->currentProjectId() != m_input.projectId) {
            if (m_state == QStringLiteral("review")) suspend();
            else if (m_state == QStringLiteral("reading")) cancel();
        }
    });
}

DocumentImportController::~DocumentImportController()
{
    if (m_state == QStringLiteral("review")) saveDraft();
    m_worker.disconnect(this);
    if (m_worker.state() != QProcess::NotRunning) {
        m_worker.kill();
        m_worker.waitForFinished(3000);
    }
}

bool DocumentImportController::canConfirm() const
{
    return m_state == QStringLiteral("review") && m_acknowledged && m_review.ready()
        && (!m_input.newProject || !m_input.projectTitle.trimmed().isEmpty());
}
QUrl DocumentImportController::previewSourceUrl() const
{
    return m_state == QStringLiteral("review") && QFileInfo::exists(m_input.temporarySource)
        ? QUrl::fromLocalFile(m_input.temporarySource) : QUrl();
}
void DocumentImportController::setAcknowledged(bool value) { m_acknowledged = value; emit changed(); }
void DocumentImportController::fail(const QString& message)
{
    m_timeout.stop();
    m_state = QStringLiteral("failed");
    m_error = message;
    m_review.setBlocks({});
    emit changed();
}

bool DocumentImportController::begin(const QUrl& source)
{
    if (m_worker.state() != QProcess::NotRunning || m_state == QStringLiteral("review")) {
        m_error = QStringLiteral("请先取消当前导入，再选择其他文件。");
        emit changed();
        return false;
    }
    m_input = {};
    m_target = m_project->scriptImportTarget();
    m_warnings.clear();
    m_error.clear();
    m_acknowledged = false;
    m_review.setBlocks({});
    m_library = m_project->libraryRoot();
    m_draftStatus.clear();
    m_draftLock.reset();
    if (m_library.isEmpty() || !source.isLocalFile()) {
        fail(QStringLiteral("请先设置资料库并选择本地文档。"));
        return false;
    }
    const QFileInfo info(source.toLocalFile());
    const auto format = info.suffix().toLower();
    if (format != QStringLiteral("docx") && format != QStringLiteral("pdf") && format != QStringLiteral("fountain") && format != QStringLiteral("fdx")) {
        fail(QStringLiteral("当前导入支持 DOCX、PDF、FDX 和 UTF-8 Fountain。"));
        return false;
    }
    QFile file(info.absoluteFilePath());
    if (!info.isFile() || !file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 32 * 1024 * 1024) {
        fail(QStringLiteral("无法读取文件，或文件为空、超过 32 MiB。"));
        return false;
    }
    const auto bytes = file.read(32 * 1024 * 1024);
    if (file.error() != QFileDevice::NoError || !file.atEnd()) {
        fail(QStringLiteral("读取文件快照失败；原文件保持不变。"));
        return false;
    }
    m_temporary = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/SceneForge-import-XXXXXX"));
    if (!m_temporary->isValid()) {
        fail(QStringLiteral("无法创建导入临时目录。"));
        return false;
    }
    m_input.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_input.projectId = m_target.value("projectId").toString();
    m_input.episodeId = m_target.value("episodeId").toString();
    m_input.targetFingerprint = m_target.value("fingerprint").toString();
    m_input.newProject = !m_project->hasOpenProject();
    if (!m_input.newProject) m_input.projectType = m_project->currentProjectType();
    m_input.projectTitle = m_input.newProject ? info.completeBaseName() : m_project->currentProjectName();
    if (m_input.newProject) {
        m_input.projectId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_input.episodeId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    m_input.episodePlan = {QVariantMap{{"id", m_input.episodeId}, {"new", m_input.newProject},
        {"title", m_input.newProject ? QStringLiteral("第 1 集") : m_target.value("episodeTitle").toString()},
        {"fingerprint", m_input.targetFingerprint}}};
    updateTarget();
    if (!lockDraft()) { fail(m_error); return false; }
    m_input.sourceName = info.fileName();
    m_input.format = format;
    m_input.sha256 = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    m_input.temporarySource = m_temporary->filePath(QStringLiteral("original.") + format);
    QSaveFile snapshot(m_input.temporarySource);
    if (!snapshot.open(QIODevice::WriteOnly) || snapshot.write(bytes) != bytes.size() || !snapshot.commit()) {
        fail(QStringLiteral("无法保存导入快照。"));
        return false;
    }
    m_state = QStringLiteral("reading");
    m_worker.start(m_workerPath, {format, m_input.temporarySource, m_temporary->filePath(QStringLiteral("result.json"))});
    m_timeout.start(m_timeoutMs);
    emit changed();
    return true;
}

void DocumentImportController::finish(int exitCode, QProcess::ExitStatus status)
{
    m_timeout.stop();
    if (m_state != QStringLiteral("reading")) return;
    if (status != QProcess::NormalExit || exitCode != 0) {
        fail(QStringLiteral("文档读取未完成，原文件和已有剧本保持不变。"));
        return;
    }
    QFile resultFile(m_temporary->filePath(QStringLiteral("result.json")));
    if (!resultFile.open(QIODevice::ReadOnly) || resultFile.size() > 32 * 1024 * 1024) {
        fail(QStringLiteral("无法读取文档识别结果。"));
        return;
    }
    const auto document = QJsonDocument::fromJson(resultFile.read(32 * 1024 * 1024));
    const auto result = document.object();
    if (!document.isObject() || result.value("version").toInt() != 1
        || result.value("format").toString() != m_input.format || !result.value("blocks").isArray()
        || !result.value("warnings").isArray() || !result.value("error").isString()) {
        fail(QStringLiteral("文档读取组件返回了无效结果。"));
        return;
    }
    if (!result.value("error").toString().isEmpty()) {
        fail(readError(result.value("error").toString()));
        return;
    }
    auto blocks = result.value("blocks").toArray().toVariantList();
    if (blocks.isEmpty() || blocks.size() > 5000) {
        fail(QStringLiteral("未找到可校正的段落，或段落数量超过 5000。请对照原件人工整理。"));
        return;
    }
    for (auto& value : blocks) {
        auto row = value.toMap();
        if (!row.value("original").isValid() || !row.value("text").isValid() || !row.value("location").isValid()) {
            fail(QStringLiteral("文档读取结果缺少正文或来源位置。"));
            return;
        }
        if (m_input.format == QStringLiteral("fountain") || m_input.format == QStringLiteral("fdx")) {
            if (!project::scriptcatalog::isBlockType(row.value("type").toString()) || !row.contains("included")) {
                fail(QStringLiteral("交换稿识别结果缺少有效的类型或采用范围。")); return;
            }
        } else {
            row.insert("type", "unstructured_text");
            row.insert("included", true);
        }
        row.insert("reviewed", false);
        row.insert("episodeId", m_input.episodeId);
        value = row;
    }
    m_input.warnings = result.value("warnings").toArray().toVariantList();
    updateWarnings();
    m_review.setBlocks(blocks);
    m_state = QStringLiteral("review");
    saveDraft();
    emit changed();
}

void DocumentImportController::updateWarnings()
{
    m_warnings.clear();
    for (const auto& code : m_input.warnings) {
        const auto text = warningText(code.toString());
        if (!m_warnings.contains(text)) m_warnings.append(text);
    }
    m_warnings.append(QStringLiteral("仅将采用的段落写入所选剧集。场景标题创建新场次，其后段落归属该场次；角色段落不会自动改写创作圣经。未采用内容仍保留在原件和导入记录中。分集建议须人工核对。"));
}

bool DocumentImportController::chooseTarget(const QString& episodeId)
{
    if (m_state != QStringLiteral("review") || m_project->currentProjectId() != m_input.projectId
        || !m_project->selectEpisode(episodeId)) return false;
    m_target = m_project->scriptImportTarget();
    m_input.episodeId = m_target.value("episodeId").toString();
    m_input.targetFingerprint = m_target.value("fingerprint").toString();
    m_input.episodePlan = {QVariantMap{{"id", m_input.episodeId}, {"new", false},
        {"title", m_target.value("episodeTitle")}, {"fingerprint", m_input.targetFingerprint}}};
    m_review.assignEpisode(0, m_input.episodeId, true);
    updateTarget();
    m_acknowledged = false;
    m_error.clear();
    scheduleSave();
    emit changed();
    return true;
}

bool DocumentImportController::confirm()
{
    if (!canConfirm()) {
        m_error = QStringLiteral("请完成段落校正，并确认目标和转换提示。");
        emit changed();
        return false;
    }
    m_input.blocks = m_review.blocks();
    if (m_library != m_project->libraryRoot()) {
        m_error = QStringLiteral("资料库已切换，请回到原资料库恢复导入草稿。");
        emit changed();
        return false;
    }
    if (!saveDraft()) return false;
    m_state = QStringLiteral("committing");
    if (!m_project->commitScriptImport(m_input, &m_error)) {
        m_state = QStringLiteral("review"); emit changed(); return false;
    }
    m_draftSaveTimer.stop();
    QString cleanupError;
    ImportDraftStore::discard(m_library, m_input.id, &cleanupError);
    m_draftLock.reset();
    emit draftsChanged();
    m_state = QStringLiteral("accepted");
    m_error.clear();
    m_temporary.reset();
    emit changed();
    return true;
}

} // 命名空间 sceneforge::documents
