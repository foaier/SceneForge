#include "projectimportcreator.h"
#include "projectrepository.h"
#include "scriptimportapplier.h"
#include "../documents/importsourcearchive.h"

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUuid>

namespace sceneforge::project {

bool createImportedProject(const QString& library, const documents::ScriptImport& input,
                           QString* projectPath, QString* error)
{
    const auto uuid = QUuid::fromString(input.projectId);
    if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != input.projectId
        || input.projectTitle.trimmed().isEmpty() || input.episodePlan.isEmpty()
        || (input.projectType != QStringLiteral("series") && input.projectType != QStringLiteral("single_short"))
        || (input.projectType == QStringLiteral("single_short") && input.episodePlan.size() != 1)) {
        *error = QStringLiteral("请填写作品名称，并核对作品类型和分集计划。");
        return false;
    }
    const auto root = QFileInfo(library).canonicalFilePath();
    if (root.isEmpty()) { *error = QStringLiteral("资料库不可用。"); return false; }
    *projectPath = QDir(root).filePath(input.projectId);
    ProjectRepository repository;
    ProjectInfo info;
    ProjectDraft draft;
    if (QFileInfo::exists(*projectPath)) {
        // 发布后应用中断时，以已提交的导入身份确认成功，不能再生成第二个作品。
        if (!repository.setLibraryRoot(root, error) || !repository.openProject(*projectPath, &info, error)
            || !repository.loadDraft(&draft, error)) return false;
        for (const auto& record : draft.documentImports) {
            if (record.id == input.id && record.sha256 == input.sha256
                && !documents::verifiedImportSource(*projectPath, record).isEmpty()) return true;
        }
        *error = QStringLiteral("作品目录已被其他内容占用，已保留现有内容。");
        return false;
    }
    // 在同一资料库临时目录中准备完整作品，全部成功后才发布到作品列表。
    QTemporaryDir staging(QDir(root).filePath(QStringLiteral(".sceneforge-import-build-XXXXXX")));
    if (!staging.isValid() || !repository.setLibraryRoot(staging.path(), error)
        || !repository.createProject(input.projectTitle, {}, input.projectType, &info, error, input.projectId)) return false;
    QString relative;
    if (!applyScriptImport(&draft, input,
            QStringLiteral("media/originals/script-imports/%1/original.%2").arg(input.id, input.format), error)
        || !documents::archiveImportSource(info.path, input, &relative, error)
        || !repository.saveDraft(draft, error)) {
        repository.closeProject();
        return false;
    }
    repository.closeProject();
    if (!QDir().rename(info.path, *projectPath)) {
        *error = QStringLiteral("无法发布新作品，导入草稿已保留，可修复目录后重试。");
        return false;
    }
    return true;
}

} // 命名空间 sceneforge::project
