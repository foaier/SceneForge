#include "sequenceimageinputs.h"
#include "visualasset.h"
#include <QJsonObject>
#include <QMap>

namespace sceneforge::project {
namespace {
bool fail(QString* error, const QString& text) { if (error) *error = text; return false; }
const VisualReferenceDraft* reference(const ProjectDraft& draft, const QString& id, QString* episode = nullptr)
{
    const VisualReferenceDraft* result = nullptr;
    for (const auto& e : draft.episodes) for (const auto& r : e.visualReferences) if (r.id == id) {
        if (result) return nullptr;
        result = &r; if (episode) *episode = e.id;
    }
    return result;
}
}
bool resolveSequenceImage(const ProjectDraft& draft, const SequenceImageSource& source, QVariantMap* output, QString* error)
{
    if (error) error->clear();
    const auto* ref = reference(draft, source.referenceId);
    if (!output || !ref) return fail(error, QStringLiteral("图片的原视觉参考缺失或身份重复，不能自动改绑其他参考。"));
    QVariantMap asset;
    for (const auto& value : ref->assets) if (value.toMap()["id"].toString() == source.assetId) {
        if (!asset.isEmpty()) return fail(error, QStringLiteral("原视觉参考中的图片身份重复。"));
        asset = value.toMap();
    }
    if (asset.isEmpty() || asset["sha256"].toString() != source.sha256)
        return fail(error, QStringLiteral("原参考中的图片缺失或摘要已变化，剪辑未换成其他候选。"));
    if (!validateVisualAssets({QJsonObject::fromVariantMap(asset)}, error)) return false;
    *output = std::move(asset); return true;
}
bool collectSequenceImages(const ProjectDraft& draft, SequenceInputPlan* plan, QJsonArray* context, QString* error)
{
    QMap<QString, QVariantMap> assets;
    for (const auto& track : plan->sequence.graphicTracks) for (const auto& clip : track.clips) if (clip.image) {
        const auto& source = *clip.image; QVariantMap asset;
        if (!resolveSequenceImage(draft, source, &asset, error)) return false;
        QString episode; const auto* ref = reference(draft, source.referenceId, &episode);
        const auto issue = [&](const QString& code, const QString& text) { plan->issues.append({clip.id, code, text}); };
        if (asset["status"] != "accepted") issue("image_not_adopted", QStringLiteral("剪辑所用图片当前不是已采用候选，保留原图选择。"));
        if (asset["rightsStatus"] == "unknown") issue("image_rights", QStringLiteral("图片使用权利尚未明确，请复核来源记录。"));
        if (episode != plan->sequence.episodeId) issue("image_other_episode", QStringLiteral("图片来源在其他分集，保留原视觉参考关系。"));
        if (source.allowUntaggedSRgb) issue("image_color_assumption", QStringLiteral("该图片允许缺少有效色彩描述时按 sRGB 解释，请核对实际色彩。"));
        if (assets.contains(source.assetId)) {
            const auto& existing = assets[source.assetId];
            for (const auto* key : {"path", "sha256", "format"}) if (existing[key] != asset[key])
                return fail(error, QStringLiteral("多个视觉参考登记了同一图片身份的不同原件。"));
        } else { assets.insert(source.assetId, asset); plan->images.append(asset); }
        // 复制的视觉参考可共享不可变原图，但各参考的采用、授权及场次关系独立进入上下文。
        context->append(QJsonObject{{"clipId", clip.id}, {"referenceId", ref->id}, {"episodeId", episode},
            {"title", ref->title}, {"description", ref->description}, {"usage", ref->usage}, {"sceneId", ref->sceneId},
            {"shotIds", QJsonArray::fromStringList(ref->shotIds)}, {"bibleItemIds", QJsonArray::fromStringList(ref->bibleItemIds)},
            {"asset", QJsonObject::fromVariantMap(asset)}});
    }
    return true;
}
} // 命名空间 sceneforge::project
