#include "continuityanalyzer.h"

#include "qualityfinding.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <algorithm>

namespace sceneforge::project {
namespace {

struct TermPair final {
    QString first;
    QString second;
};

QString normalized(const QString& value)
{
    QString result = value.trimmed().toLower();
    result.remove(QRegularExpression(QStringLiteral("\\s+")));
    return result;
}

QString shotText(const ShotDraft& shot,
                 const SceneDraft* scene,
                 const EpisodeDraft& episode)
{
    QStringList lines{shot.title, shot.description, shot.design.subject,
                      shot.design.action, shot.design.emotion};
    if (scene != nullptr) {
        lines.append(scene->breakdown.location);
        lines.append(scene->breakdown.timeOfDay);
        lines.append(scene->breakdown.setting);
        lines.append(scene->breakdown.characters);
        lines.append(scene->breakdown.props);
    }
    for (const QString& blockId : shot.scriptBlockIds) {
        const auto block = std::find_if(episode.scriptBlocks.cbegin(), episode.scriptBlocks.cend(),
            [&blockId](const ScriptBlockDraft& candidate) { return candidate.id == blockId; });
        if (block != episode.scriptBlocks.cend()) lines.append(block->text);
    }
    return lines.join(QLatin1Char('\n'));
}

const SceneDraft* sceneFor(const EpisodeDraft& episode, const QString& sceneId)
{
    const auto found = std::find_if(episode.scenes.cbegin(), episode.scenes.cend(),
        [&sceneId](const SceneDraft& scene) { return scene.id == sceneId; });
    return found == episode.scenes.cend() ? nullptr : &*found;
}

QSet<QString> linkedBibleIds(const EpisodeDraft& episode, const ShotDraft& shot)
{
    QSet<QString> result;
    for (const QString& id : shot.bibleItemIds) result.insert(id);
    if (const SceneDraft* scene = sceneFor(episode, shot.sceneId)) {
        for (const QString& id : scene->bibleItemIds) result.insert(id);
    }
    return result;
}

const BibleItemDraft* bibleItem(const ProjectDraft& project, const QString& id)
{
    const auto found = std::find_if(project.bibleItems.cbegin(), project.bibleItems.cend(),
        [&id](const BibleItemDraft& item) { return item.id == id; });
    return found == project.bibleItems.cend() ? nullptr : &*found;
}

QString sceneLabel(const EpisodeDraft& episode, const SceneDraft* scene)
{
    return scene == nullptr ? QStringLiteral("未关联场次")
        : QStringLiteral("场次 %1：%2").arg(scene->sortOrder + 1).arg(scene->title);
}

bool requestedShot(const ShotDraft& shot,
                   const QString& scopeType,
                   const QString& targetId)
{
    if (scopeType == QStringLiteral("project") || scopeType == QStringLiteral("episode")) return true;
    if (scopeType == QStringLiteral("scene")) return shot.sceneId == targetId;
    return scopeType == QStringLiteral("shot") && shot.id == targetId;
}

bool requestedScene(const SceneDraft& scene,
                    const EpisodeDraft& episode,
                    const QString& scopeType,
                    const QString& targetId)
{
    if (scopeType == QStringLiteral("project") || scopeType == QStringLiteral("episode")) return true;
    if (scopeType == QStringLiteral("scene")) return scene.id == targetId;
    if (scopeType == QStringLiteral("shot")) {
        const auto shot = std::find_if(episode.shots.cbegin(), episode.shots.cend(),
            [&targetId](const ShotDraft& item) { return item.id == targetId; });
        return shot != episode.shots.cend() && shot->sceneId == scene.id;
    }
    return false;
}

void appendFinding(QVariantList* findings,
                   const QString& code,
                   const QString& scopeId,
                   const QString& location,
                   const QString& title,
                   const QString& reason,
                   const QString& suggestion,
                   const QString& evidence,
                   const QVariantMap& reviewedStatuses,
                   const EpisodeDraft& episode,
                   const QString& sceneId,
                   const QString& shotId = {},
                   const QString& relatedShotId = {})
{
    const QString fingerprint = QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("episodeId"), episode.id},
        {QStringLiteral("sceneId"), sceneId},
        {QStringLiteral("shotId"), shotId},
        {QStringLiteral("relatedShotId"), relatedShotId},
        {QStringLiteral("evidence"), evidence}
    }).toJson(QJsonDocument::Compact));
    QVariantMap finding = qualityFinding(code, scopeId, location, title, reason,
                                         suggestion, fingerprint, reviewedStatuses);
    finding.insert(QStringLiteral("episodeId"), episode.id);
    if (!sceneId.isEmpty()) finding.insert(QStringLiteral("sceneId"), sceneId);
    if (!shotId.isEmpty()) finding.insert(QStringLiteral("shotId"), shotId);
    if (!relatedShotId.isEmpty()) finding.insert(QStringLiteral("relatedShotId"), relatedShotId);
    findings->append(finding);
}

bool isIgnoredEntityToken(const QString& token)
{
    static const QSet<QString> ignored{
        QStringLiteral("待定"), QStringLiteral("未知"), QStringLiteral("暂定"),
        QStringLiteral("暂无"), QStringLiteral("无"), QStringLiteral("不适用"),
        QStringLiteral("室内"), QStringLiteral("室外"), QStringLiteral("内景"),
        QStringLiteral("外景"), QStringLiteral("场景"), QStringLiteral("主要人物")};
    return token.isEmpty() || ignored.contains(token.trimmed());
}

QStringList entityTokens(const QString& value)
{
    QStringList result;
    static const QRegularExpression separators(QStringLiteral("[、,，;；/\\n\\r]+"));
    for (QString token : value.split(separators, Qt::SkipEmptyParts)) {
        token = token.trimmed();
        token.remove(QRegularExpression(QStringLiteral("^[（(【\\[\\s]+|[）)】\\]\\s]+$")));
        if (!isIgnoredEntityToken(token) && token.size() <= 80) result.append(token);
    }
    return result;
}

void appendUnregisteredNames(const ProjectDraft& project,
                             const EpisodeDraft& episode,
                             const SceneDraft& scene,
                             const QString& fieldText,
                             const QString& expectedType,
                             const QString& entityLabel,
                             const QVariantMap& reviewedStatuses,
                             QVariantList* findings)
{
    QSet<QString> linkedIds;
    for (const QString& id : scene.bibleItemIds) linkedIds.insert(id);
    for (const ShotDraft& shot : episode.shots) {
        if (shot.sceneId == scene.id) {
            for (const QString& id : shot.bibleItemIds) linkedIds.insert(id);
        }
    }
    for (const QString& token : entityTokens(fieldText)) {
        const QString needle = normalized(token);
        QList<const BibleItemDraft*> matches;
        for (const BibleItemDraft& item : project.bibleItems) {
            if (item.itemType == expectedType
                && (needle.contains(normalized(item.name)) || normalized(item.name).contains(needle))) {
                matches.append(&item);
            }
        }
        if (matches.size() > 1) continue;
        const BibleItemDraft* matched = matches.isEmpty() ? nullptr : matches.first();
        const bool linked = matched != nullptr && linkedIds.contains(matched->id);
        if (linked) continue;
        const QString code = matched == nullptr
            ? QStringLiteral("continuity_%1_unregistered").arg(expectedType)
            : QStringLiteral("continuity_%1_reference_missing").arg(expectedType);
        const QString evidence = QStringLiteral("%1=%2; match=%3")
            .arg(entityLabel, token, matched == nullptr ? QStringLiteral("none") : matched->id);
        appendFinding(findings, code, scene.id,
            episode.title + QStringLiteral(" · ") + sceneLabel(episode, &scene),
            matched == nullptr ? QStringLiteral("可能出现未登记的%1").arg(entityLabel)
                               : QStringLiteral("%1尚未关联到当前场次").arg(entityLabel),
            matched == nullptr
                ? QStringLiteral("结构化场次字段列出了“%1”，作品创作圣经中没有同类别的明确名称。这里只做名称匹配，不能判断它是否为别名或临时描述。 ").arg(token)
                : QStringLiteral("“%1”已在创作圣经中登记，但当前场次和场内镜头没有关联该稳定条目。 ").arg(matched->name),
            QStringLiteral("核对是否需要补充设定或建立关联；若这是临时称呼、别名或有意省略，可以忽略此提示。"),
            evidence, reviewedStatuses, episode, scene.id,
            [&episode, &scene]() {
                const auto shot = std::find_if(episode.shots.cbegin(), episode.shots.cend(),
                    [&scene](const ShotDraft& value) { return value.sceneId == scene.id; });
                return shot == episode.shots.cend() ? QString() : shot->id;
            }());
    }
}

void appendShotEntityFindings(const ProjectDraft& project,
                              const EpisodeDraft& episode,
                              const ShotDraft& shot,
                              const QVariantMap& reviewedStatuses,
                              QVariantList* findings)
{
    const SceneDraft* scene = sceneFor(episode, shot.sceneId);
    const QString location = episode.title + QStringLiteral(" · ")
        + sceneLabel(episode, scene) + QStringLiteral(" · 镜头 %1：%2")
              .arg(shot.sortOrder + 1).arg(shot.title);
    const QString shotText = normalized(QStringList{
        shot.title, shot.description, shot.design.subject, shot.design.action,
        shot.design.emotion}.join(QLatin1Char('\n')));
    const QString subject = shot.design.subject.trimmed();
    const QString normalizedSubject = normalized(subject);
    const QSet<QString> linkedIds = linkedBibleIds(episode, shot);

    struct EntityType final {
        QString id;
        QString label;
        QString sceneNames;
    };
    const QList<EntityType> entityTypes{
        {QStringLiteral("character"), QStringLiteral("角色"),
         scene == nullptr ? QString() : scene->breakdown.characters},
        {QStringLiteral("location"), QStringLiteral("地点"),
         scene == nullptr ? QString() : scene->breakdown.location},
        {QStringLiteral("prop"), QStringLiteral("道具"),
         scene == nullptr ? QString() : scene->breakdown.props}
    };

    for (const EntityType& type : entityTypes) {
        const QString normalizedSceneNames = normalized(type.sceneNames);
        for (const BibleItemDraft& item : project.bibleItems) {
            if (item.itemType != type.id) continue;
            const QString name = normalized(item.name);
            if (name.isEmpty() || !shotText.contains(name) || linkedIds.contains(item.id)) continue;

            const bool linkedInScene = scene != nullptr
                && (scene->bibleItemIds.contains(item.id)
                    || std::any_of(episode.shots.cbegin(), episode.shots.cend(),
                        [&scene, &item](const ShotDraft& other) {
                            return other.sceneId == scene->id
                                && other.bibleItemIds.contains(item.id);
                        }));
            if (normalizedSceneNames.contains(name) && !linkedInScene) continue;

            const QString evidence = QStringLiteral("%1=%2; shot=%3; subject=%4; action=%5; description=%6")
                .arg(type.id, item.name, shot.id, shot.design.subject,
                     shot.design.action, shot.description);
            appendFinding(findings,
                QStringLiteral("continuity_%1_reference_missing").arg(type.id),
                shot.id, location,
                QStringLiteral("镜头提到未关联的已登记%1").arg(type.label),
                QStringLiteral("镜头文字包含创作圣经中已登记的%1“%2”，但该条目尚未关联此镜头或所属场次。这里只按名称匹配，不识别别名或否定语境。")
                    .arg(type.label, item.name),
                QStringLiteral("确认此名称是否指该设定；若是，请将条目关联到镜头或场次。若只是同名文字或有意不关联，可复核后忽略。"),
                evidence, reviewedStatuses, episode, shot.sceneId, shot.id);
        }
    }

    if (normalizedSubject.isEmpty()) return;
    const QStringList subjectParts = subject.split(
        QRegularExpression(QStringLiteral("[、,，;；/和与及]+")), Qt::SkipEmptyParts);
    const QString sceneNames = scene == nullptr ? QString()
        : normalized(scene->breakdown.characters + QLatin1Char('\n')
                     + scene->breakdown.location + QLatin1Char('\n')
                     + scene->breakdown.props);
    for (const QString& rawPart : subjectParts) {
        const QStringList tokens = entityTokens(rawPart);
        for (const QString& token : tokens) {
            const QString normalizedToken = normalized(token);
            if (normalizedToken.isEmpty() || sceneNames.contains(normalizedToken)) continue;
            const bool matchesBibleEntity = std::any_of(
                project.bibleItems.cbegin(), project.bibleItems.cend(),
                [&normalizedToken](const BibleItemDraft& item) {
                    if (item.itemType != QStringLiteral("character")
                        && item.itemType != QStringLiteral("location")
                        && item.itemType != QStringLiteral("prop")) return false;
                    const QString name = normalized(item.name);
                    return !name.isEmpty()
                        && (normalizedToken.contains(name) || name.contains(normalizedToken));
                });
            if (matchesBibleEntity) continue;

            const QString evidence = QStringLiteral("subject=%1; shot=%2; scene=%3")
                .arg(token, shot.id, shot.sceneId);
            appendFinding(findings, QStringLiteral("continuity_subject_unregistered"),
                shot.id, location, QStringLiteral("镜头主体可能未登记"),
                QStringLiteral("镜头“主体”字段中的“%1”未与创作圣经中同名的角色、地点或道具匹配。它可能是新对象、别名或一般描述；仅凭词面不能确定。")
                    .arg(token),
                QStringLiteral("确认是否需要登记或关联角色、地点、道具；若为泛指、临时主体或有意不登记，可复核后忽略。"),
                evidence, reviewedStatuses, episode, shot.sceneId, shot.id);
        }
    }
}

QList<QString> matchingLinkedTypes(const ProjectDraft& project,
                                   const EpisodeDraft& episode,
                                   const ShotDraft& first,
                                   const ShotDraft& second,
                                   const QString& itemType)
{
    const QSet<QString> firstIds = linkedBibleIds(episode, first);
    const QSet<QString> secondIds = linkedBibleIds(episode, second);
    QList<QString> result;
    for (const QString& id : firstIds) {
        if (!secondIds.contains(id)) continue;
        const BibleItemDraft* item = bibleItem(project, id);
        if (item != nullptr && item->itemType == itemType) result.append(id);
    }
    return result;
}

bool hasEitherDirection(const QString& firstText,
                        const QString& secondText,
                        const QList<TermPair>& pairs,
                        QString* firstTerm,
                        QString* secondTerm)
{
    const QString first = normalized(firstText);
    const QString second = normalized(secondText);
    for (const TermPair& pair : pairs) {
        const QString left = normalized(pair.first);
        const QString right = normalized(pair.second);
        if ((first.contains(left) && second.contains(right))
            || (first.contains(right) && second.contains(left))) {
            if (firstTerm) *firstTerm = first.contains(left) ? pair.first : pair.second;
            if (secondTerm) *secondTerm = first.contains(left) ? pair.second : pair.first;
            return true;
        }
    }
    return false;
}

QStringList unanchoredActionTerms(const QString& sourceText, const QString& actionText)
{
    static const QList<QStringList> actionFamilies{
        {QStringLiteral("进入"), QStringLiteral("走进"), QStringLiteral("冲进"),
         QStringLiteral("闯入"), QStringLiteral("跑进"), QStringLiteral("踏入")},
        {QStringLiteral("离开"), QStringLiteral("走出"), QStringLiteral("离去"),
         QStringLiteral("逃离"), QStringLiteral("跑出"), QStringLiteral("退出")},
        {QStringLiteral("打开"), QStringLiteral("推开"), QStringLiteral("拉开"),
         QStringLiteral("开启"), QStringLiteral("掀开"), QStringLiteral("拨开")},
        {QStringLiteral("关闭"), QStringLiteral("关上"), QStringLiteral("合上"),
         QStringLiteral("锁上"), QStringLiteral("掩上")},
        {QStringLiteral("拿起"), QStringLiteral("拾起"), QStringLiteral("捡起"),
         QStringLiteral("抓起"), QStringLiteral("取出")},
        {QStringLiteral("放下"), QStringLiteral("放回"), QStringLiteral("搁下"),
         QStringLiteral("摆下")},
        {QStringLiteral("点亮"), QStringLiteral("点燃"), QStringLiteral("亮起")},
        {QStringLiteral("熄灭"), QStringLiteral("扑灭"), QStringLiteral("吹灭")},
        {QStringLiteral("出现"), QStringLiteral("现身"), QStringLiteral("露面"),
         QStringLiteral("显现")},
        {QStringLiteral("消失"), QStringLiteral("不见"), QStringLiteral("隐去")},
        {QStringLiteral("启动"), QStringLiteral("开始"), QStringLiteral("发动")},
        {QStringLiteral("停止"), QStringLiteral("停下"), QStringLiteral("终止")},
        {QStringLiteral("发现"), QStringLiteral("找到"), QStringLiteral("看见"),
         QStringLiteral("察觉")},
        {QStringLiteral("撕开"), QStringLiteral("拆开"), QStringLiteral("撕碎"),
         QStringLiteral("撕毁")},
        {QStringLiteral("写下"), QStringLiteral("记录"), QStringLiteral("刻下")},
        {QStringLiteral("跌倒"), QStringLiteral("摔倒"), QStringLiteral("倒下"),
         QStringLiteral("坠落")},
        {QStringLiteral("坐下"), QStringLiteral("落座")},
        {QStringLiteral("站起"), QStringLiteral("起身"), QStringLiteral("站起来")},
        {QStringLiteral("挥手"), QStringLiteral("招手")},
        {QStringLiteral("转身"), QStringLiteral("回头"), QStringLiteral("转过身")},
        {QStringLiteral("交给"), QStringLiteral("递给"), QStringLiteral("递出")},
        {QStringLiteral("接过"), QStringLiteral("接住"), QStringLiteral("接下")},
        {QStringLiteral("追赶"), QStringLiteral("追上"), QStringLiteral("追逐")},
        {QStringLiteral("逃跑"), QStringLiteral("逃走")}
    };

    const QString normalizedSource = normalized(sourceText);
    const QString normalizedAction = normalized(actionText);
    QStringList result;
    for (const QStringList& family : actionFamilies) {
        QString actionTerm;
        bool foundInSource = false;
        for (const QString& term : family) {
            const QString normalizedTerm = normalized(term);
            if (actionTerm.isEmpty() && normalizedAction.contains(normalizedTerm)) {
                actionTerm = term;
            }
            if (normalizedSource.contains(normalizedTerm)) foundInSource = true;
        }
        if (!actionTerm.isEmpty() && !foundInSource) result.append(actionTerm);
    }
    return result;
}

void appendConflict(QVariantList* findings,
                    const EpisodeDraft& episode,
                    const ShotDraft& first,
                    const ShotDraft& second,
                    const QString& code,
                    const QString& title,
                    const QString& category,
                    const QString& firstText,
                    const QString& secondText,
                    const QString& firstTerm,
                    const QString& secondTerm,
                    const QVariantMap& reviewedStatuses)
{
    const SceneDraft* firstScene = sceneFor(episode, first.sceneId);
    const SceneDraft* secondScene = sceneFor(episode, second.sceneId);
    const QString sceneName = first.sceneId == second.sceneId
        ? sceneLabel(episode, firstScene)
        : sceneLabel(episode, firstScene) + QStringLiteral(" / ") + sceneLabel(episode, secondScene);
    const QString firstEvidence = QStringLiteral("%1：%2").arg(first.title, firstText.trimmed());
    const QString secondEvidence = QStringLiteral("%1：%2").arg(second.title, secondText.trimmed());
    appendFinding(findings, code, second.id,
        episode.title + QStringLiteral(" · ") + sceneName + QStringLiteral(" · ")
            + first.title + QStringLiteral(" / ") + second.title,
        title,
        QStringLiteral("相邻镜头对同一%1出现了两种相反的明确表述：“%2”与“%3”。这里只标记文字线索，不能判断故事时间推进、转场或创作意图。\n依据：\n%4\n%5")
            .arg(category, firstTerm, secondTerm, firstEvidence, secondEvidence),
        QStringLiteral("核对两个镜头的先后关系、变化过程和设定依据；若变化有意，请记录理由。"),
        first.id + QLatin1Char('|') + second.id + QLatin1Char('|')
            + firstText + QLatin1Char('|') + secondText,
        reviewedStatuses, episode, second.sceneId, second.id, first.id);
}

void appendPairConflicts(const ProjectDraft& project,
                         const EpisodeDraft& episode,
                         const QVariantMap& reviewedStatuses,
                         const QString& scopeType,
                         const QString& targetId,
                         QVariantList* findings)
{
    QList<const ShotDraft*> shots;
    for (const ShotDraft& shot : episode.shots) shots.append(&shot);
    std::sort(shots.begin(), shots.end(), [](const ShotDraft* left, const ShotDraft* right) {
        if (left->sortOrder != right->sortOrder) return left->sortOrder < right->sortOrder;
        return left->id < right->id;
    });

    const QList<TermPair> characterPairs{
        {QStringLiteral("长发"), QStringLiteral("短发")},
        {QStringLiteral("有疤"), QStringLiteral("无疤")},
        {QStringLiteral("健在"), QStringLiteral("已去世")}};
    const QList<TermPair> locationPairs{
        {QStringLiteral("室内"), QStringLiteral("室外")},
        {QStringLiteral("内景"), QStringLiteral("外景")}};
    const QList<TermPair> propPairs{
        {QStringLiteral("打开"), QStringLiteral("关闭")},
        {QStringLiteral("完好"), QStringLiteral("破损")}};
    const QList<TermPair> relationshipPairs{
        {QStringLiteral("朋友"), QStringLiteral("敌人")},
        {QStringLiteral("信任"), QStringLiteral("怀疑")},
        {QStringLiteral("陌生"), QStringLiteral("熟悉")}};
    const QList<TermPair> timePairs{
        {QStringLiteral("白天"), QStringLiteral("夜晚")},
        {QStringLiteral("清晨"), QStringLiteral("深夜")},
        {QStringLiteral("日出"), QStringLiteral("午夜")}};
    const QList<TermPair> environmentPairs{
        {QStringLiteral("晴天"), QStringLiteral("雨天")},
        {QStringLiteral("无雪"), QStringLiteral("大雪")},
        {QStringLiteral("无风"), QStringLiteral("狂风")}};
    const QList<TermPair> stylePairs{
        {QStringLiteral("实拍"), QStringLiteral("二维动画")},
        {QStringLiteral("二维动画"), QStringLiteral("三维动画")},
        {QStringLiteral("写实摄影"), QStringLiteral("动态漫画")}};
    const QStringList colors{QStringLiteral("红"), QStringLiteral("橙"), QStringLiteral("黄"),
        QStringLiteral("绿"), QStringLiteral("蓝"), QStringLiteral("紫"), QStringLiteral("黑"),
        QStringLiteral("白"), QStringLiteral("灰"), QStringLiteral("粉")};
    const QStringList garments{QStringLiteral("外套"), QStringLiteral("制服"), QStringLiteral("衬衫"),
        QStringLiteral("连衣裙"), QStringLiteral("裙子"), QStringLiteral("长袍"), QStringLiteral("衣服")};

    const auto addIfMatch = [&](const ShotDraft& first, const ShotDraft& second,
                                const QString& firstText, const QString& secondText,
                                const QString& itemType, const QList<TermPair>& pairs,
                                const QString& code, const QString& title, const QString& category) {
        if (matchingLinkedTypes(project, episode, first, second, itemType).isEmpty()) return;
        QString firstTerm;
        QString secondTerm;
        if (hasEitherDirection(firstText, secondText, pairs, &firstTerm, &secondTerm)) {
            appendConflict(findings, episode, first, second, code, title,
                           category, firstText, secondText, firstTerm, secondTerm, reviewedStatuses);
        }
    };

    for (qsizetype index = 1; index < shots.size(); ++index) {
        const ShotDraft& first = *shots[index - 1];
        const ShotDraft& second = *shots[index];
        if (!requestedShot(first, scopeType, targetId)
            && !requestedShot(second, scopeType, targetId)) continue;
        const SceneDraft* firstScene = sceneFor(episode, first.sceneId);
        const SceneDraft* secondScene = sceneFor(episode, second.sceneId);
        const QString firstText = shotText(first, firstScene, episode);
        const QString secondText = shotText(second, secondScene, episode);

        addIfMatch(first, second, firstText, secondText, QStringLiteral("character"), characterPairs,
            QStringLiteral("continuity_character_conflict"), QStringLiteral("角色外观可能不连续"), QStringLiteral("角色"));
        addIfMatch(first, second, firstText, secondText, QStringLiteral("location"), locationPairs,
            QStringLiteral("continuity_location_conflict"), QStringLiteral("地点状态可能不连续"), QStringLiteral("地点"));
        addIfMatch(first, second, firstText, secondText, QStringLiteral("prop"), propPairs,
            QStringLiteral("continuity_prop_conflict"), QStringLiteral("道具状态可能不连续"), QStringLiteral("道具"));
        addIfMatch(first, second, firstText, secondText, QStringLiteral("relationship"), relationshipPairs,
            QStringLiteral("continuity_relationship_conflict"), QStringLiteral("人物关系表述可能冲突"), QStringLiteral("人物关系"));

        if (matchingLinkedTypes(project, episode, first, second, QStringLiteral("character")).isEmpty()) continue;
        if (first.design.visualToneDeviation == QStringLiteral("intentional")
            || second.design.visualToneDeviation == QStringLiteral("intentional")) {
            // 用户明确标注为有意偏离的镜头不再重复报成视觉连续性冲突。
        } else {
            QString firstTerm;
            QString secondTerm;
            bool costumeConflict = false;
            for (const QString& garment : garments) {
                if (!firstText.contains(garment, Qt::CaseInsensitive)
                    || !secondText.contains(garment, Qt::CaseInsensitive)) continue;
                for (const QString& firstColor : colors) {
                    if (!firstText.contains(firstColor + QStringLiteral("色") + garment)
                        && !firstText.contains(firstColor + garment)) continue;
                    for (const QString& secondColor : colors) {
                        if (firstColor == secondColor
                            || (!secondText.contains(secondColor + QStringLiteral("色") + garment)
                                && !secondText.contains(secondColor + garment))) continue;
                        firstTerm = firstColor + garment;
                        secondTerm = secondColor + garment;
                        costumeConflict = true;
                        break;
                    }
                    if (costumeConflict) break;
                }
                if (costumeConflict) break;
            }
            if (costumeConflict) {
                appendConflict(findings, episode, first, second,
                    QStringLiteral("continuity_costume_conflict"), QStringLiteral("服装颜色可能不连续"),
                    QStringLiteral("服装"), firstText, secondText, firstTerm, secondTerm, reviewedStatuses);
            }
        }

        if (first.sceneId == second.sceneId && firstScene != nullptr) {
            QString firstTerm;
            QString secondTerm;
            if (hasEitherDirection(firstScene->breakdown.timeOfDay, secondText, timePairs,
                                   &firstTerm, &secondTerm)
                || hasEitherDirection(firstText, secondText, timePairs, &firstTerm, &secondTerm)) {
                appendConflict(findings, episode, first, second,
                    QStringLiteral("continuity_time_conflict"), QStringLiteral("时间表述可能不连续"),
                    QStringLiteral("时间"), firstText, secondText, firstTerm, secondTerm, reviewedStatuses);
            }
            if (hasEitherDirection(firstScene->breakdown.setting, secondText, environmentPairs,
                                   &firstTerm, &secondTerm)
                || hasEitherDirection(firstText, secondText, environmentPairs, &firstTerm, &secondTerm)) {
                appendConflict(findings, episode, first, second,
                    QStringLiteral("continuity_environment_conflict"), QStringLiteral("环境表述可能不连续"),
                    QStringLiteral("环境"), firstText, secondText, firstTerm, secondTerm, reviewedStatuses);
            }
        }

        // 场次例外允许跨场风格转换，同场内部的风格矛盾仍需提示。
        const bool sceneStyleTransition = first.sceneId != second.sceneId
            && ((firstScene && !firstScene->breakdown.visualToneException.trimmed().isEmpty())
                || (secondScene && !secondScene->breakdown.visualToneException.trimmed().isEmpty()));
        if (!sceneStyleTransition
            && first.design.visualToneDeviation != QStringLiteral("intentional")
            && second.design.visualToneDeviation != QStringLiteral("intentional")) {
            QString firstTerm;
            QString secondTerm;
            if (hasEitherDirection(firstText, secondText, stylePairs, &firstTerm, &secondTerm)) {
                appendConflict(findings, episode, first, second,
                    QStringLiteral("continuity_visual_style_conflict"), QStringLiteral("视觉风格可能不连续"),
                    QStringLiteral("视觉风格"), firstText, secondText, firstTerm, secondTerm, reviewedStatuses);
            }
        }
    }
}

} // namespace

QVariantList ContinuityAnalyzer::analyzeEpisode(const ProjectDraft& project,
                                               const EpisodeDraft& episode,
                                               const QVariantMap& reviewedStatuses,
                                               const QString& scopeType,
                                               const QString& targetId)
{
    QVariantList findings;
    for (const SceneDraft& scene : episode.scenes) {
        if (!requestedScene(scene, episode, scopeType, targetId)) continue;
        appendUnregisteredNames(project, episode, scene, scene.breakdown.characters,
            QStringLiteral("character"), QStringLiteral("角色"), reviewedStatuses, &findings);
        appendUnregisteredNames(project, episode, scene, scene.breakdown.location,
            QStringLiteral("location"), QStringLiteral("地点"), reviewedStatuses, &findings);
        appendUnregisteredNames(project, episode, scene, scene.breakdown.props,
            QStringLiteral("prop"), QStringLiteral("道具"), reviewedStatuses, &findings);
    }

    for (const ShotDraft& shot : episode.shots) {
        if (!requestedShot(shot, scopeType, targetId)) continue;
        appendShotEntityFindings(project, episode, shot, reviewedStatuses, &findings);
        if (shot.design.action.trimmed().isEmpty()) continue;
        const SceneDraft* scene = sceneFor(episode, shot.sceneId);
        QStringList sourceLines;
        for (const QString& blockId : shot.scriptBlockIds) {
            const auto block = std::find_if(episode.scriptBlocks.cbegin(), episode.scriptBlocks.cend(),
                [&blockId](const ScriptBlockDraft& candidate) { return candidate.id == blockId; });
            if (block != episode.scriptBlocks.cend()
                && (block->blockType == QStringLiteral("action")
                    || block->blockType == QStringLiteral("scene_description")
                    || block->blockType == QStringLiteral("unstructured_text"))) {
                sourceLines.append(block->text);
            }
        }
        const QString location = episode.title + QStringLiteral(" · ") + sceneLabel(episode, scene)
            + QStringLiteral(" · 镜头 %1：%2").arg(shot.sortOrder + 1).arg(shot.title);
        if (sourceLines.isEmpty()) {
            const QString evidence = shot.design.action + QLatin1Char('|') + shot.description;
            appendFinding(&findings, QStringLiteral("continuity_event_source_unknown"), shot.id,
                location, QStringLiteral("镜头动作是否引入未定义事件待确认"),
                QStringLiteral("镜头有动作描述，但没有关联可核对的剧本动作段落；仅凭画面文字无法判断它是剧本事件、镜头补充还是有意新增内容。"),
                QStringLiteral("检查场次剧本和镜头意图；需要时关联动作或场景描述段落，确认是有意新增事件时记录复核理由。"),
                evidence, reviewedStatuses, episode, shot.sceneId, shot.id);
            continue;
        }
        static const QList<TermPair> eventPairs{
            {QStringLiteral("打开"), QStringLiteral("关闭")},
            {QStringLiteral("进入"), QStringLiteral("离开")},
            {QStringLiteral("拿起"), QStringLiteral("放下")},
            {QStringLiteral("点亮"), QStringLiteral("熄灭")},
            {QStringLiteral("出现"), QStringLiteral("消失")},
            {QStringLiteral("启动"), QStringLiteral("停止")}};
        const QString sourceText = sourceLines.join(QLatin1Char('\n'));
        QString sourceTerm;
        QString shotTerm;
        const bool hasOppositeAction = hasEitherDirection(
            sourceText, shot.design.action, eventPairs, &sourceTerm, &shotTerm);
        if (hasOppositeAction) {
            appendFinding(&findings, QStringLiteral("continuity_event_conflict"), shot.id,
                location, QStringLiteral("镜头动作可能偏离剧本事件"),
                QStringLiteral("关联剧本动作与镜头动作包含相反词线索：“%1”与“%2”。这里只比较显式文字，不能判断是否存在中间动作或有意改编。\n剧本：%3\n镜头：%4")
                    .arg(sourceTerm, shotTerm, sourceText, shot.design.action),
                QStringLiteral("核对原剧本和镜头动作；若镜头有意改变事件方向，请记录理由。"),
                sourceText + QLatin1Char('|') + shot.design.action, reviewedStatuses,
                episode, shot.sceneId, shot.id);
            continue;
        }

        const QStringList unanchoredTerms = unanchoredActionTerms(
            sourceText, shot.design.action);
        if (!unanchoredTerms.isEmpty()) {
            const QString evidence = QStringLiteral("剧本动作：%1\n镜头动作：%2")
                .arg(sourceText, shot.design.action);
            appendFinding(&findings, QStringLiteral("continuity_event_unanchored"), shot.id,
                location, QStringLiteral("镜头动作可能超出关联剧本"),
                QStringLiteral("受限动作词表识别到“%1”，但关联剧本动作中没有同类词。此结果只提示可能的事件差异；不能判断它是镜头表现、补充动作、词语改写还是有意改编。\n%2")
                    .arg(unanchoredTerms.join(QStringLiteral("、")), evidence),
                QStringLiteral("核对剧本与镜头动作；如属必要的镜头表现或有意新增，请人工复核并记录理由。"),
                evidence, reviewedStatuses, episode, shot.sceneId, shot.id);
        }
    }

    appendPairConflicts(project, episode, reviewedStatuses, scopeType, targetId, &findings);
    return findings;
}

} // namespace sceneforge::project
