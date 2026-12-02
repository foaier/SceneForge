#include "projectcontroller.h"
#include "scriptexportbuilder.h"

namespace sceneforge::project {

QVariantList ProjectController::scriptExportChoices() const
{
    QVariantList result;
    if (!hasOpenProject()) return result;
    for (const auto& episode : m_draft.episodes) {
        QVariantList versions{QVariantMap{{"id", "current"},
            {"label", exportVersionLabel(QStringLiteral("current"), episode.contentStatus, episode.brief.language)}}};
        for (const auto& version : episode.scriptVersions) {
            versions.append(QVariantMap{{"id", version.id}, {"label", exportVersionLabel(version.versionType, version.contentStatus, version.language)
                + QStringLiteral(" · ") + version.id.left(8)}});
        }
        result.append(QVariantMap{{"id", episode.id}, {"title", episode.title}, {"versions", versions}});
    }
    return result;
}

QVariantMap ProjectController::scriptExportSnapshot(const QVariantMap& options, QString* error) const
{
    if (!hasOpenProject()) { *error = QStringLiteral("请先打开作品。"); return {}; }
    return buildScriptExport(m_draft, currentProjectName(), options, error);
}

} // 命名空间 sceneforge::project
