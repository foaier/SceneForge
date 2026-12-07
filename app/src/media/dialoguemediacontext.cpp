#include "dialoguemediacontext.h"
#include "dialoguecandidate.h"
#include "../project/projectcontroller.h"

namespace sceneforge::media {
namespace {
project::MediaAssetDraft assetFromView(const QVariantMap& value)
{
    project::MediaAssetDraft asset;
    asset.id = value.value("id").toString(); asset.mediaType = value.value("mediaType").toString();
    asset.sourceName = value.value("sourceName").toString(); asset.relativePath = value.value("relativePath").toString();
    asset.format = value.value("format").toString(); asset.sha256 = value.value("sha256").toString();
    asset.fileSize = value.value("fileSize").toLongLong(); asset.sourceType = value.value("sourceType").toString();
    asset.rightsStatus = value.value("rightsStatus").toString(); asset.createdAt = value.value("createdAt").toString();
    return asset;
}
}
QVariantMap dialogueMediaContext(const project::ProjectController& projects, const QString& lineId, const QString& candidateId)
{
    const auto line = projects.dialogueAudioSnapshot(lineId);
    QVariantMap candidate, shot;
    for (const auto& value : line.value("candidates").toList()) if (value.toMap().value("id") == candidateId) candidate = value.toMap();
    if (candidate.isEmpty()) return {};
    for (const auto& value : projects.shots()) if (value.toMap().value("id") == candidate.value("shotId")) shot = value.toMap();
    QSet<QString> linked;
    for (const auto& value : shot.value("mediaAssets").toList()) linked.insert(value.toMap().value("assetId").toString());
    QVariantList references;
    for (const auto& value : projects.mediaAssets()) {
        const auto asset = value.toMap();
        if (linked.contains(asset.value("id").toString()) && QStringList{"video", "subtitle"}.contains(asset.value("mediaType").toString())) references.append(asset);
    }
    return {{"projectId", projects.currentProjectId()}, {"root", projects.currentProjectPath()},
        {"episodeId", projects.currentEpisodeId()}, {"line", line.value("line")}, {"input", line.value("input")}, {"candidate", candidate},
        {"shotId", shot.value("id")}, {"shotTitle", shot.value("title")}, {"references", references},
        {"savedSelection", projects.dialogueMediaLinkStatus(lineId, candidateId)}};
}
QVariantMap dialogueMediaIdentity(QVariantMap context)
{
    auto audio = context.value("candidate").toMap(); audio.remove("fileMissing");
    context.insert("candidate", audio);
    auto link = context.value("savedSelection").toMap(); link.remove("status"); link.remove("message");
    context.insert("savedSelection", link);
    QVariantList references;
    for (const auto& item : context.value("references").toList()) {
        auto asset = item.toMap(); asset.remove("available"); references.append(asset);
    }
    context.insert("references", references);
    return context;
}
bool prepareDialogueMediaCheck(const QVariantMap& context, const QString& videoId, const QString& subtitleId,
    bool subtitleScopeConfirmed, DialogueMediaCheckInput* input, QString* error)
{
    *input = {};
    const auto candidate = context.value("candidate").toMap();
    if (context.isEmpty() || context.value("shotId").toString().isEmpty() || candidate.value("positionUnresolved").toBool()) {
        *error = QStringLiteral("请先为录音候选确认本集目标镜头和时间位置，再向该镜头导入视频或字幕。"); return false;
    }
    input->root = context.value("root").toString(); input->text = context.value("line").toMap().value("text").toString();
    input->language = context.value("line").toMap().value("language").toString(); input->audioAsset = candidate.value("asset").toMap();
    for (const auto& value : context.value("references").toList()) {
        const auto asset = value.toMap();
        if (asset.value("id") == videoId && asset.value("mediaType") == "video") input->video = assetFromView(asset);
        if (!subtitleId.isEmpty() && asset.value("id") == subtitleId && asset.value("mediaType") == "subtitle") input->subtitle = assetFromView(asset);
    }
    if (input->video.id.isEmpty() || (!subtitleId.isEmpty() && (input->subtitle.id.isEmpty() || !subtitleScopeConfirmed))) {
        *error = QStringLiteral("请选择当前镜头关联的视频；选择字幕时须确认其语言与零秒位置。"); return false;
    }
    return decodeDialogueCandidate(candidate, &input->audio, error);
}
} // 命名空间 sceneforge::media
