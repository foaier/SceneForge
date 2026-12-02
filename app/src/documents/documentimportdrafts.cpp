#include "documentimportcontroller.h"
#include "importdraftstore.h"
#include "../project/projectcontroller.h"

#include <QDir>
#include <QFileInfo>

namespace sceneforge::documents {

QVariantList DocumentImportController::savedDrafts() const
{
    return ImportDraftStore::list(m_project->libraryRoot());
}

bool DocumentImportController::discardSavedDraft(const QString& id)
{
    const auto directory = ImportDraftStore::directory(m_project->libraryRoot(), id, false);
    const auto path = QDir(directory).filePath(QStringLiteral("draft.lock"));
    if (directory.isEmpty() || QFileInfo(path).isSymLink()) {
        m_error = QStringLiteral("无法定位导入草稿。"); emit changed(); return false;
    }
    QLockFile lock(path);
    if (!lock.tryLock(0)) {
        m_error = QStringLiteral("该导入草稿正在使用，请先关闭校正窗口。"); emit changed(); return false;
    }
    if (!ImportDraftStore::discard(m_project->libraryRoot(), id, &m_error)) { emit changed(); return false; }
    m_error.clear();
    emit draftsChanged(); emit changed(); return true;
}

bool DocumentImportController::lockDraft()
{
    const auto directory = ImportDraftStore::directory(m_library, m_input.id, true);
    const auto path = QDir(directory).filePath(QStringLiteral("draft.lock"));
    if (directory.isEmpty() || QFileInfo(path).isSymLink()) {
        m_error = QStringLiteral("无法访问导入草稿目录。");
        return false;
    }
    m_draftLock = std::make_unique<QLockFile>(path);
    if (!m_draftLock->tryLock(0)) {
        m_draftLock.reset();
        m_error = QStringLiteral("该导入草稿正在另一窗口使用，请关闭该窗口后重试。");
        return false;
    }
    return true;
}

void DocumentImportController::scheduleSave()
{
    if (m_state != QStringLiteral("review")) return;
    m_draftStatus = QStringLiteral("校正修改待暂存");
    m_draftSaveTimer.start();
}

bool DocumentImportController::saveDraft()
{
    m_draftSaveTimer.stop();
    if (m_state != QStringLiteral("review")) return false;
    m_input.blocks = m_review.blocks();
    QString error;
    if (!m_draftLock || !ImportDraftStore::save(m_library, m_input, &error)) {
        m_draftStatus = QStringLiteral("暂存失败，修改仍在当前窗口");
        m_error = error.isEmpty() ? QStringLiteral("导入草稿未锁定，无法保存。") : error;
        m_draftError = m_error;
        emit changed();
        return false;
    }
    if (m_error == m_draftError) m_error.clear();
    m_draftError.clear();
    m_draftStatus = QStringLiteral("导入草稿已暂存，可关闭后继续校正");
    emit draftsChanged();
    emit changed();
    return true;
}

bool DocumentImportController::suspend()
{
    if (m_state != QStringLiteral("review") || !saveDraft()) return false;
    m_state = QStringLiteral("suspended");
    m_acknowledged = false;
    m_draftLock.reset();
    m_temporary.reset();
    m_review.setBlocks({});
    emit changed();
    return true;
}

bool DocumentImportController::flushDraft()
{
    return m_state != QStringLiteral("review") || saveDraft();
}

bool DocumentImportController::cancel()
{
    if (m_draftLock && m_state != QStringLiteral("accepted")
        && !ImportDraftStore::discard(m_library, m_input.id, &m_error)) {
        emit changed();
        return false;
    }
    m_draftSaveTimer.stop();
    m_timeout.stop();
    m_state = QStringLiteral("cancelled");
    m_error.clear();
    m_worker.kill();
    m_draftLock.reset();
    m_review.setBlocks({});
    m_acknowledged = false;
    emit changed();
    emit draftsChanged();
    return true;
}

bool DocumentImportController::resume(const QString& id)
{
    if (m_worker.state() != QProcess::NotRunning || m_state == QStringLiteral("review")) {
        m_error = QStringLiteral("请先暂存或放弃当前导入。");
        emit changed();
        return false;
    }
    ScriptImport restored;
    if (!ImportDraftStore::load(m_project->libraryRoot(), id, &restored, &m_error)) {
        emit changed(); return false;
    }
    if (m_project->hasOpenProject() && m_project->currentProjectId() != restored.projectId) {
        m_error = QStringLiteral("请先关闭当前作品，再恢复其他作品的导入草稿。");
        emit changed(); return false;
    }
    m_draftLock.reset();
    m_library = m_project->libraryRoot();
    m_input = restored;
    if (!lockDraft()) { emit changed(); return false; }
    const auto path = QDir(m_library).filePath(restored.projectId);
    if (!m_project->hasOpenProject() && (!restored.newProject || QFileInfo::exists(path))) {
        if (!m_project->openProject(path)) {
            m_error = m_project->errorMessage(); m_draftLock.reset(); emit changed(); return false;
        }
    }
    // 数据库提交成功、清理暂存之前中断时，只报告已完成，不再追加。
    for (const auto& value : m_project->documentImports()) {
        if (value.toMap().value("id").toString() != restored.id) continue;
        m_state = QStringLiteral("accepted");
        ImportDraftStore::discard(m_library, restored.id, &m_error);
        m_draftLock.reset();
        m_error = QStringLiteral("这份导入已完成，已打开作品，不会重复写入。");
        emit draftsChanged(); emit changed(); return true;
    }
    if (restored.newProject && m_project->hasOpenProject()) {
        m_error = QStringLiteral("新作品身份已存在但没有对应导入记录，请核对资料库。");
        m_draftLock.reset(); emit changed(); return false;
    }
    m_state = QStringLiteral("idle");
    m_review.setBlocks(restored.blocks);
    updateTarget();
    updateWarnings();
    m_acknowledged = false;
    m_error.clear();
    m_state = QStringLiteral("review");
    m_draftStatus = QStringLiteral("已恢复导入草稿，请重新核对目标和转换提示");
    emit changed();
    return true;
}

} // 命名空间 sceneforge::documents
