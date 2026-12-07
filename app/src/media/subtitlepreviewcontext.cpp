#include "subtitlepreviewcontext.h"
#include "dialoguemediacontext.h"
#include "../project/projectcontroller.h"

namespace sceneforge::media {
QVariantMap subtitlePreviewContext(const project::ProjectController& projects,
                                  const QString& trackId, const QString& segmentId)
{
    const auto snapshot = projects.subtitleTrackSnapshot(trackId);
    const auto track = snapshot.value("track").toMap();
    QVariantMap segment;
    QVariantList peers;
    for (const auto& value : track.value("segments").toList()) {
        const auto entry = value.toMap();
        if (entry.value("id") == segmentId) segment = entry;
        else peers.append(entry);
    }
    if (segment.isEmpty()) return {};
    auto context = dialogueMediaContext(projects, segment.value("dialogueId").toString(), segment.value("candidateId").toString());
    context.insert("projectId", projects.currentProjectId());
    context.insert("root", projects.currentProjectPath());
    context.insert("episodeId", projects.currentEpisodeId());
    context.insert("subtitleSnapshot", snapshot);
    context.insert("formalSubtitle", QVariantMap{{"trackId", trackId}, {"trackRevisionId", track.value("revisionId")},
        {"language", track.value("language")}, {"shotId", track.value("shotId")}, {"coordinateLabel", track.value("coordinateLabel")},
        {"cue", segment}, {"peers", peers}});
    context.insert("subtitleError", subtitleMediaScopeError(track, context));
    return context;
}
QString subtitleMediaScopeError(const QVariantMap& track, const QVariantMap& context)
{
    const auto candidate = context.value("candidate").toMap();
    const auto line = context.value("line").toMap();
    QString error;
    if (track.value("shotId").toString().isEmpty())
        error = QStringLiteral("该字幕使用本集零点，尚未关联实际剪辑序列，不能直接用镜头视频预览。");
    else if (track.value("positionUnresolved").toBool())
        error = QStringLiteral("字幕时间零点需要重新定位，请先核对录音位置并创建对应字幕草案。");
    else if (candidate.isEmpty() || context.value("shotId").toString().isEmpty())
        error = QStringLiteral("字幕对应的对白、录音或镜头已不存在，请先恢复或重新建立对应关系。");
    else if (candidate.value("shotId") != track.value("shotId") || candidate.value("positionUnresolved").toBool()
        || line.value("language") != track.value("language"))
        error = QStringLiteral("字幕与录音的语言或时间零点不一致，请先核对对应关系。");
    else if (candidate.value("status") != "accepted")
        error = QStringLiteral("字幕关联录音已不再采用，请从当前采用录音创建字幕，或明确恢复原录音后再预览。");
    return error;
}
}
