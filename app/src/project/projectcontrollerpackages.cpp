#include "projectcontroller.h"

#include "projectpackageinspection.h"
#include "projectpackagejob.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QUuid>

namespace sceneforge::project {
namespace {
ProjectPackageContents packageContents(const QVariantMap& options)
{
    const auto selected = [&options](const QString& key) {
        return !options.contains(key) || options.value(key).toBool();
    };
    return {selected(QStringLiteral("storyAndScript")), selected(QStringLiteral("creativeBible")),
        selected(QStringLiteral("storyboard")), selected(QStringLiteral("visualReferences")),
        selected(QStringLiteral("versions")), selected(QStringLiteral("media")),
        options.value(QStringLiteral("restrictLanguages")).toBool(),
        options.value(QStringLiteral("languages")).toStringList(),
        selected(QStringLiteral("subtitles")), selected(QStringLiteral("sounds")),
        selected(QStringLiteral("notes")), selected(QStringLiteral("editSequences")),
        options.value(QStringLiteral("restrictSequenceVersions")).toBool(),
        options.value(QStringLiteral("sequenceVersionIds")).toStringList(),
        selected(QStringLiteral("sourceReport")), selected(QStringLiteral("rightsReport")), selected(QStringLiteral("checkReport"))};
}
} // 匿名命名空间

QStringList ProjectController::projectPackageLanguages() const
{
    QStringList result;
    QSet<QString> known;
    const auto append = [&result, &known](const QString& value) {
        const QString language = value.trimmed();
        const QString key = language.toCaseFolded();
        if (!language.isEmpty() && !known.contains(key)) {
            known.insert(key);
            result.append(language);
        }
    };
    append(m_draft.brief.language);
    for (const auto& episode : m_draft.episodes) {
        append(episode.brief.language);
        for (const auto& version : episode.scriptVersions) append(version.language);
    }
    for (const auto& line : m_draft.dialogueLines) append(line.language);
    for (const auto& track : m_draft.subtitleTracks) append(track.language);
    for (const auto& profile : m_draft.voiceProfiles) append(profile.language);
    for (const auto& cue : m_draft.soundCues) append(cue.language);
    for (const auto& sequence : m_draft.editSequences) append(sequence.language);
    for (const auto& item : m_draft.bibleItems) {
        if (item.itemType != QStringLiteral("localization_term")) continue;
        append(item.details.value(QStringLiteral("sourceLanguage")).toString());
        append(item.details.value(QStringLiteral("targetLanguage")).toString());
    }
    return result;
}

QVariantList ProjectController::projectPackageSequences() const
{
    QVariantList result;
    for (const auto& sequence : m_draft.editSequences)
        result.append(QVariantMap{{"versionId", sequence.versionId}, {"name", sequence.name},
            {"language", sequence.language}, {"episodeId", sequence.episodeId}});
    return result;
}

QVariantMap ProjectController::projectPackagePreview() const { return m_projectPackagePreview; }

void ProjectController::cancelProjectPackagePreview()
{
    if (m_packagePreviewJob) m_packagePreviewJob->cancel();
    m_packagePreviewContext.clear();
    m_packagePreviewOptions.clear();
    if (m_projectPackagePreview.isEmpty()) return;
    m_projectPackagePreview.clear();
    m_projectPackageOptions.clear();
    emit projectPackagePreviewChanged();
}

bool ProjectController::preparePackagePreview(const QUrl& parentDirectory, QString* canonicalParent)
{
    if (!ensureNoPackageTask()) return false;
    cancelProjectPackagePreview();
    if (!hasOpenProject()) {
        setError(QStringLiteral("请先打开要打包的作品。"));
        return false;
    }
    if (!persistDraftImmediately()) return false;
    const auto parent = QFileInfo(parentDirectory.toLocalFile()).canonicalFilePath();
    const auto source = QFileInfo(currentProjectPath()).canonicalFilePath();
    if (!parentDirectory.isLocalFile() || parent.isEmpty() || !QFileInfo(parent).isDir()
        || !QFileInfo(parent).isWritable() || parent.compare(source, Qt::CaseInsensitive) == 0
        || parent.startsWith(source + QLatin1Char('/'), Qt::CaseInsensitive)) {
        setError(QStringLiteral("请选择作品目录之外可写的资料包保存目录。"));
        return false;
    }
    *canonicalParent = parent;
    return true;
}

bool ProjectController::previewProjectPackage(const QUrl& parentDirectory, const QVariantMap& options)
{
    QString parent;
    if (!preparePackagePreview(parentDirectory, &parent)) return false;
    QString error;
    auto preview = inspectProjectPackage(m_repository.currentProject(), packageContents(options), &error);
    if (preview.isEmpty()) {
        setError(error);
        return false;
    }
    const auto name = QStringLiteral("SceneForge-%1.sfpackage").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    preview.insert(QStringLiteral("targetPath"), QDir(parent).filePath(name));
    preview.insert(QStringLiteral("projectName"), currentProjectName());
    m_projectPackageOptions = options;
    m_projectPackagePreview = preview;
    clearError();
    emit projectPackagePreviewChanged();
    return true;
}

void ProjectController::initializePackagePreviewJob()
{
    m_packagePreviewJob = new ProjectPackageJob(this);
    connect(m_packagePreviewJob, &ProjectPackageJob::changed, this, &ProjectController::packagePreviewChanged);
    connect(m_packagePreviewJob, &ProjectPackageJob::finished, this, [this] {
        const auto context = m_packagePreviewContext;
        const auto options = m_packagePreviewOptions;
        m_packagePreviewContext.clear();
        m_packagePreviewOptions.clear();
        const auto state = m_packagePreviewJob->status().value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("cancelled")) {
            clearError();
            setOperationMessage(QStringLiteral("资料包预览已取消，未创建资料包；请重新检查范围。"));
        } else if (state == QStringLiteral("completed")) {
            const auto parent = context.value(QStringLiteral("parentDirectory")).toString();
            if (context.isEmpty() || !hasOpenProject() || m_saveState != SaveState::Saved
                || context.value(QStringLiteral("projectId")).toString() != currentProjectId()
                || QFileInfo(parent).canonicalFilePath() != parent || !QFileInfo(parent).isWritable()) {
                m_packagePreviewError = QStringLiteral("作品或保存位置已变化，请重新预览资料包。");
                setError(m_packagePreviewError);
                return;
            }
            auto preview = m_packagePreviewJob->preview();
            preview.insert(QStringLiteral("targetPath"), context.value(QStringLiteral("targetPath")));
            preview.insert(QStringLiteral("projectName"), context.value(QStringLiteral("projectName")));
            m_projectPackagePreview = preview;
            m_projectPackageOptions = options;
            clearError();
            emit projectPackagePreviewChanged();
        } else {
            setError(m_packagePreviewJob->status().value(QStringLiteral("error")).toString());
        }
    });
}

bool ProjectController::packagePreviewBusy() const
{
    return m_packagePreviewJob && m_packagePreviewJob->busy();
}

QVariantMap ProjectController::packagePreviewStatus() const
{
    auto status = m_packagePreviewJob ? m_packagePreviewJob->status() : QVariantMap{};
    if (!m_packagePreviewError.isEmpty()) {
        status.insert(QStringLiteral("state"), QStringLiteral("failed"));
        status.insert(QStringLiteral("error"), m_packagePreviewError);
        status.insert(QStringLiteral("phase"), QStringLiteral("预览已失效"));
    }
    return status;
}

bool ProjectController::startProjectPackagePreview(const QUrl& parentDirectory, const QVariantMap& options)
{
    QString parent;
    if (!preparePackagePreview(parentDirectory, &parent)) return false;
    const auto project = m_repository.currentProject();
    const auto name = QStringLiteral("SceneForge-%1.sfpackage").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    m_packagePreviewContext = {{QStringLiteral("projectId"), project.id},
        {QStringLiteral("projectName"), project.name}, {QStringLiteral("parentDirectory"), parent},
        {QStringLiteral("targetPath"), QDir(parent).filePath(name)}};
    m_packagePreviewOptions = options;
    m_packagePreviewError.clear();
    clearError();
    setOperationMessage({});
    return m_packagePreviewJob->start(PackagePreviewRequest{project, packageContents(options)});
}

bool ProjectController::confirmProjectPackage()
{
    if (!ensureNoPackageTask()) return false;
    if (!hasOpenProject() || m_projectPackagePreview.isEmpty()
        || m_projectPackagePreview.value(QStringLiteral("projectId")).toString() != currentProjectId()
        || m_saveState != SaveState::Saved) {
        cancelProjectPackagePreview();
        setError(QStringLiteral("资料包预览已失效，请重新预览并确认。"));
        return false;
    }
    const auto target = m_projectPackagePreview.value(QStringLiteral("targetPath")).toString();
    const auto token = m_projectPackagePreview.value(QStringLiteral("token")).toString();
    QString error;
    if (!ProjectPackageService::createPackage(m_repository.currentProject(), target,
            packageContents(m_projectPackageOptions), &error, token)) {
        cancelProjectPackagePreview();
        setError(error);
        return false;
    }
    cancelProjectPackagePreview();
    clearError();
    setOperationMessage(QStringLiteral("资料包已创建：") + target);
    return true;
}

void ProjectController::initializePackageCreateJob()
{
    m_packageCreateJob = new ProjectPackageJob(this);
    connect(m_packageCreateJob, &ProjectPackageJob::changed, this, &ProjectController::packageCreateChanged);
    connect(m_packageCreateJob, &ProjectPackageJob::finished, this, [this] {
        const auto state = m_packageCreateJob->status().value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("completed")) {
            clearError();
            setOperationMessage(QStringLiteral("资料包已创建：") + m_packageCreateJob->outputPath());
        } else if (state == QStringLiteral("cancelled")) {
            clearError();
            setOperationMessage(m_packageCreateInvalidated
                ? QStringLiteral("作品内容已变化，本次打包已取消并清理临时文件，请重新预览。")
                : QStringLiteral("资料包创建已取消，临时文件已清理；原作品保持不变。"));
        } else {
            setError(m_packageCreateJob->status().value(QStringLiteral("error")).toString());
        }
    });
    const auto contentChanged = [this] {
        if (packageCreateBusy()) {
            m_packageCreateInvalidated = true;
            m_packageCreateJob->cancel();
        }
    };
    connect(this, &ProjectController::draftChanged, this, contentChanged);
    connect(this, &ProjectController::projectChanged, this, contentChanged);
}

bool ProjectController::packageCreateBusy() const
{
    return m_packageCreateJob && m_packageCreateJob->busy();
}

QVariantMap ProjectController::packageCreateStatus() const
{
    auto status = m_packageCreateJob ? m_packageCreateJob->status() : QVariantMap{};
    status.insert(QStringLiteral("contentChanged"), m_packageCreateInvalidated);
    return status;
}

bool ProjectController::startProjectPackage()
{
    if (!ensureNoPackageTask()) return false;
    if (!hasOpenProject() || m_projectPackagePreview.isEmpty()
        || m_projectPackagePreview.value(QStringLiteral("projectId")).toString() != currentProjectId()
        || m_saveState != SaveState::Saved) {
        cancelProjectPackagePreview();
        setError(QStringLiteral("资料包预览已失效，请重新预览并确认。"));
        return false;
    }
    const PackageCreateRequest request{m_repository.currentProject(),
        m_projectPackagePreview.value(QStringLiteral("targetPath")).toString(),
        packageContents(m_projectPackageOptions),
        m_projectPackagePreview.value(QStringLiteral("token")).toString()};
    cancelProjectPackagePreview();
    m_packageCreateInvalidated = false;
    clearError();
    setOperationMessage({});
    return m_packageCreateJob->start(request);
}

bool ProjectController::cancelProjectPackage()
{
    return m_packageCreateJob && m_packageCreateJob->cancel();
}

} // 命名空间 sceneforge::project
