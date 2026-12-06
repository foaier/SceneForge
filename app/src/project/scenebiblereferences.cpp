#include "scenebiblereferences.h"

#include <QHash>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {

bool isSceneBibleType(const QString& type)
{
    return type == QStringLiteral("character") || type == QStringLiteral("location") || type == QStringLiteral("prop");
}

bool validateSceneBibleReferences(const QStringList& ids, const QList<BibleItemDraft>& items, QString* error)
{
    QSet<QString> seen;
    for (const auto& id : ids) {
        const auto item = std::find_if(items.cbegin(), items.cend(), [&](const BibleItemDraft& value) { return value.id == id; });
        if (seen.contains(id) || item == items.cend() || !isSceneBibleType(item->itemType)) {
            if (error) *error = QStringLiteral("场次关联包含重复、已删除或不支持的设定；仅可选择本作品的角色、地点和道具。");
            return false;
        }
        seen.insert(id);
    }
    if (error) error->clear();
    return true;
}

QList<StoryImpactDraft> sceneBibleChangeImpacts(const ProjectDraft& previous, const ProjectDraft& current,
    const BibleItemDraft& source, const BibleItemDraft* replacement, const QString& summary)
{
    QList<StoryImpactDraft> result;
    const auto describe = [](const BibleItemDraft& item) {
        static const QHash<QString, QString> labels{
            {"identity", QStringLiteral("身份")}, {"goal", QStringLiteral("目标")},
            {"motivation", QStringLiteral("动机")}, {"conflict", QStringLiteral("冲突")},
            {"experience", QStringLiteral("经历")}, {"personality", QStringLiteral("性格")},
            {"speechStyle", QStringLiteral("说话方式")}, {"appearance", QStringLiteral("外观")},
            {"costume", QStringLiteral("常用服装")}, {"hairstyle", QStringLiteral("发型")},
            {"ageAppearance", QStringLiteral("年龄感")}, {"bodyType", QStringLiteral("体态")},
            {"signatureFeatures", QStringLiteral("标志特征")},
            {"relationships", QStringLiteral("人物关系")}, {"growth", QStringLiteral("成长")},
            {"function", QStringLiteral("功能")}, {"timeConditions", QStringLiteral("时间条件")},
            {"visualFeatures", QStringLiteral("视觉特征")}, {"availableProps", QStringLiteral("可用道具")},
            {"limitations", QStringLiteral("限制")}, {"owner", QStringLiteral("归属")},
            {"constraints", QStringLiteral("约束")}};
        const auto certainty = item.certaintyStatus == QStringLiteral("confirmed") ? QStringLiteral("确定")
            : item.certaintyStatus == QStringLiteral("immutable") ? QStringLiteral("禁止改变")
            : item.certaintyStatus == QStringLiteral("undecided") ? QStringLiteral("待决定") : QStringLiteral("暂定");
        QStringList lines{QStringLiteral("%1（%2）").arg(item.name, certainty), item.description};
        for (auto field = item.details.cbegin(); field != item.details.cend(); ++field) {
            if (!field.value().toString().isEmpty())
                lines.append(labels.value(field.key(), field.key()) + QStringLiteral("：") + field.value().toString());
        }
        return lines.join(QLatin1Char('\n'));
    };
    for (const auto& episode : current.episodes) {
        const auto oldEpisode = std::find_if(previous.episodes.cbegin(), previous.episodes.cend(),
            [&](const EpisodeDraft& item) { return item.id == episode.id; });
        QSet<QString> sceneIds;
        if (oldEpisode != previous.episodes.cend()) {
            for (const auto& scene : oldEpisode->scenes) if (scene.bibleItemIds.contains(source.id)) sceneIds.insert(scene.id);
        }
        for (const auto& scene : episode.scenes) if (scene.bibleItemIds.contains(source.id)) sceneIds.insert(scene.id);
        if (sceneIds.isEmpty()) continue;
        const auto base = [&](const QString& sceneId) {
            StoryImpactDraft impact;
            impact.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            impact.sourceItemId = source.id;
            impact.sourceItemName = source.name;
            impact.changeSummary = summary + QStringLiteral("；通过场次设定关联定位，请人工复核。");
            impact.episodeId = episode.id;
            impact.episodeTitle = episode.title;
            impact.sceneId = sceneId;
            for (const auto& scene : episode.scenes) if (scene.id == sceneId) impact.sceneTitle = scene.title;
            impact.evidence = QStringLiteral("原设定：%1\n当前设定：%2").arg(describe(source),
                replacement ? describe(*replacement) : QStringLiteral("已删除；原说明和引用证据保留供复核。"));
            impact.assessmentStatus = QStringLiteral("located");
            return impact;
        };
        for (const auto& scene : episode.scenes) {
            if (!sceneIds.contains(scene.id)) continue;
            auto impact = base(scene.id);
            impact.targetType = QStringLiteral("scene");
            result.append(impact);
        }
        // 包含之前所属场次，防止同一保存内移走的镜头遗漏上游变化。
        QSet<QString> shotIds;
        if (oldEpisode != previous.episodes.cend()) {
            for (const auto& shot : oldEpisode->shots) if (sceneIds.contains(shot.sceneId)) shotIds.insert(shot.id);
        }
        for (const auto& shot : episode.shots) {
            if (!sceneIds.contains(shot.sceneId) && !shotIds.contains(shot.id)) continue;
            shotIds.insert(shot.id);
            auto impact = base(shot.sceneId);
            impact.targetType = QStringLiteral("shot");
            impact.shotId = shot.id;
            impact.shotTitle = shot.title;
            result.append(impact);
        }
        const auto linked = [&](const VisualReferenceDraft& reference) {
            return sceneIds.contains(reference.sceneId) || std::any_of(reference.shotIds.cbegin(), reference.shotIds.cend(),
                [&](const QString& id) { return shotIds.contains(id); });
        };
        QSet<QString> previousReferences;
        if (oldEpisode != previous.episodes.cend()) {
            for (const auto& reference : oldEpisode->visualReferences) if (linked(reference)) previousReferences.insert(reference.id);
        }
        for (const auto& reference : episode.visualReferences) {
            if (!linked(reference) && !previousReferences.contains(reference.id)) continue;
            auto impact = base(reference.sceneId);
            impact.targetType = QStringLiteral("visual_reference");
            impact.visualReferenceId = reference.id;
            impact.visualReferenceTitle = reference.title;
            result.append(impact);
        }
    }
    return result;
}
} // 命名空间 sceneforge::project
