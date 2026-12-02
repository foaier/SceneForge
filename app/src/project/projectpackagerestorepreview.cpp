#include "projectpackagerestorepreview.h"

#include "projectpackagecontrol.h"
#include "projectpackageinspection.h"
#include "projectpackagemanifest.h"
#include "../platform/librarypathvalidator.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QUuid>

namespace sceneforge::project {

QVariantMap inspectPackageRestore(const QString& source, const QString& targetRoot,
                                  const QString& name, QString* error,
                                  const ProjectPackageControl* control)
{
    QString ignoredError;
    if (!error) error = &ignoredError;
    error->clear();
    const auto checkpoint = [&](const QString& phase, int percent) {
        if (control && control->progress) control->progress(phase, percent);
        if (!control || !control->cancelled || !control->cancelled()) return true;
        *error = QStringLiteral("资料包预览已取消。");
        return false;
    };
    if (!checkpoint(QStringLiteral("检查恢复位置"), -1)) return {};
    if (source.isEmpty() || targetRoot.isEmpty()
        || QFileInfo(source).canonicalFilePath() != source || !QFileInfo(source).isDir()
        || QFileInfo(targetRoot).canonicalFilePath() != targetRoot || !QFileInfo(targetRoot).isDir()
        || !QFileInfo(targetRoot).isWritable()
        || source.compare(targetRoot, Qt::CaseInsensitive) == 0
        || targetRoot.startsWith(source + QLatin1Char('/'), Qt::CaseInsensitive)) {
        *error = QStringLiteral("资料包或恢复位置已变化，请重新选择包目录之外可写的位置。");
        return {};
    }
    if (!platform::validateLibraryPath(targetRoot, error)) return {};
    ProjectPackageManifest inspection;
    if (!readProjectPackageManifest(source, &inspection, error, control)) {
        return {};
    }
    const auto manifest = inspection.contents;
    const auto includes = manifest.value(QStringLiteral("includes")).toObject();
    const auto included = [&includes](const QString& key) {
        return !includes.contains(key) || includes.value(key).toBool();
    };
    const QList<QPair<QString, QString>> categories{
        {QStringLiteral("storyAndScript"), QStringLiteral("故事与剧本")},
        {QStringLiteral("creativeBible"), QStringLiteral("创作圣经（角色、地点和设定）")},
        {QStringLiteral("storyboard"), QStringLiteral("分镜")},
        {QStringLiteral("visualReferences"), QStringLiteral("视觉参考记录")},
        {QStringLiteral("versions"), QStringLiteral("版本与历史记录")},
        {QStringLiteral("media"), QStringLiteral("媒体文件")}
    };
    QStringList includedNames;
    QStringList omittedNames;
    for (const auto& [key, label] : categories) {
        const bool retained = included(key)
            && (key != QStringLiteral("versions") || included(QStringLiteral("storyAndScript")));
        (retained ? includedNames : omittedNames).append(label);
    }
    if (includes.value(QStringLiteral("persistentFiles")).toBool())
        includedNames.append(QStringLiteral("其余持久文件（移除前备份）"));
    QStringList warnings;
    const auto visualSources = manifest.value(QStringLiteral("visualSources")).toArray();
    for (const auto& value : visualSources) {
        const auto item = value.toObject();
        if (item.value("fileStatus") != QStringLiteral("included"))
            warnings.append(QStringLiteral("参考图片未随包提供：") + item.value("source").toString());
        if (item.value("rightsStatus") == QStringLiteral("unknown"))
            warnings.append(QStringLiteral("参考图片授权待确认：") + item.value("source").toString());
    }
    const auto sources = manifest.value(QStringLiteral("sourceDocuments")).toArray();
    qsizetype checked = 0;
    if (!checkpoint(QStringLiteral("汇总恢复范围与缺失项"), sources.isEmpty() ? -1 : 0)) return {};
    for (const auto& sourceRecord : sources) {
        if (!checkpoint(QStringLiteral("汇总恢复范围与缺失项"), static_cast<int>(100 * checked++ / sources.size()))) return {};
        warnings.append(packageSourceWarnings(QJsonArray{sourceRecord}));
    }
    if (!manifest.contains(QStringLiteral("sourceDocuments")))
        warnings.append(QStringLiteral("旧资料包未记录逐项原件状态，恢复时将核验实际文件并提示缺失项。"));
    const auto sourceName = manifest.value(QStringLiteral("sourceProjectName")).toString();
    const auto projectId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!checkpoint(QStringLiteral("恢复预览检查完成"), 100)) return {};
    return {
        {QStringLiteral("packagePath"), source},
        {QStringLiteral("libraryRoot"), targetRoot},
        {QStringLiteral("targetPath"), QDir(targetRoot).filePath(projectId)},
        {QStringLiteral("projectId"), projectId},
        {QStringLiteral("projectName"), name.trimmed().isEmpty() ? sourceName + QStringLiteral("（恢复副本）") : name.trimmed()},
        {QStringLiteral("sourceName"), sourceName},
        {QStringLiteral("token"), inspection.digest},
        {QStringLiteral("included"), includedNames},
        {QStringLiteral("omitted"), omittedNames},
        {QStringLiteral("warnings"), warnings},
        {QStringLiteral("visualImageCount"), visualSources.size()},
        {QStringLiteral("fileCount"), manifest.value(QStringLiteral("files")).toArray().size()},
        {QStringLiteral("totalBytes"), inspection.totalBytes}
    };
}

} // 命名空间 sceneforge::project
