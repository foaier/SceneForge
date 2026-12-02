#include "scriptimportapplier.h"
#include "scriptcatalog.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <QMap>
#include <QSet>

#include <algorithm>

namespace sceneforge::project {
namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
}

QString importTargetFingerprint(const EpisodeDraft& episode)
{
    QJsonArray blocks;
    for (const auto& block : episode.scriptBlocks) {
        blocks.append(QJsonObject{{"id", block.id}, {"scene", block.sceneId}, {"type", block.blockType},
            {"text", block.text}, {"status", block.contentStatus}, {"order", block.sortOrder}});
    }
    QJsonArray scenes;
    for (const auto& scene : episode.scenes) {
        scenes.append(QJsonObject{{"id", scene.id}, {"title", scene.title}, {"order", scene.sortOrder}});
    }
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(QJsonObject{
        {"episode", episode.id}, {"title", episode.title}, {"status", episode.contentStatus},
        {"language", episode.brief.language}, {"blocks", blocks}, {"scenes", scenes}}).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
}

bool applyScriptImport(ProjectDraft* draft, const documents::ScriptImport& input,
                       const QString& relativeSourcePath, QString* error)
{
    if (std::any_of(draft->documentImports.cbegin(), draft->documentImports.cend(),
        [&](const auto& record) { return record.id == input.id; })) {
        *error = QStringLiteral("这份导入结果已写入，不能重复追加。");
        return false;
    }
    auto plan = input.episodePlan;
    if (plan.isEmpty()) plan.append(QVariantMap{{"id", input.episodeId},
        {"fingerprint", input.targetFingerprint}, {"new", false}});
    if (input.blocks.isEmpty() || input.blocks.size() > 5000 || plan.size() > 500) {
        *error = QStringLiteral("导入结果为空或超出当前可校正范围。");
        return false;
    }
    // 全部目标都在副本中验证和修改，任意一集失败都不能留下部分结果。
    auto next = *draft;
    QMap<QString, int> targets;
    QMap<QString, QString> sceneIds;
    QSet<QString> touched;
    QJsonArray reportTargets;
    for (const auto& value : plan) {
        const auto item = value.toMap();
        const auto id = item.value("id").toString();
        if (QUuid::fromString(id).isNull() || targets.contains(id)) {
            *error = QStringLiteral("分集计划包含无效或重复的剧集身份。");
            return false;
        }
        auto target = std::find_if(next.episodes.begin(), next.episodes.end(),
            [&](const auto& episode) { return episode.id == id; });
        if (item.value("new").toBool()) {
            if (target != next.episodes.end() || item.value("title").toString().trimmed().isEmpty()) {
                *error = QStringLiteral("新增剧集的身份冲突或名称为空。");
                return false;
            }
            EpisodeDraft episode;
            episode.id = id;
            episode.title = item.value("title").toString().trimmed();
            episode.sortOrder = static_cast<int>(next.episodes.size());
            next.episodes.append(episode);
            target = next.episodes.end() - 1;
        } else if (target == next.episodes.end()
                   || importTargetFingerprint(*target) != item.value("fingerprint").toString()) {
            *error = QStringLiteral("目标剧集在预览后发生变化，请重新选择目标并核对后确认。");
            return false;
        }
        targets.insert(id, static_cast<int>(target - next.episodes.begin()));
        reportTargets.append(QJsonObject{{"id", id}, {"title", target->title}, {"new", item.value("new").toBool()}});
    }
    QJsonArray reportBlocks;
    qsizetype textSize = 0;
    for (const auto& entry : input.blocks) {
        auto row = entry.toMap();
        const auto text = row.value("text").toString();
        const auto type = row.value("type").toString();
        const auto id = row.value("episodeId", input.episodeId).toString();
        textSize += text.size();
        if (!row.value("reviewed").toBool() || !scriptcatalog::isBlockType(type)
            || textSize > 4000000 || !targets.contains(id)) {
            *error = QStringLiteral("请核对全部段落、类型和所属剧集；正文总量不能超过当前限额。");
            return false;
        }
        row.insert("episodeId", id);
        if (row.value("included").toBool()) {
            auto& episode = next.episodes[targets.value(id)];
            if (!touched.contains(id)) {
                const auto old = std::find_if(draft->episodes.cbegin(), draft->episodes.cend(),
                    [&](const auto& value) { return value.id == id; });
                if (old != draft->episodes.cend()) {
                    ScriptVersionDraft previous;
                    previous.id = newId();
                    previous.language = old->brief.language;
                    previous.versionType = QStringLiteral("original");
                    previous.contentStatus = old->contentStatus == QStringLiteral("confirmed")
                        ? QStringLiteral("confirmed") : QStringLiteral("draft");
                    previous.blocks = old->scriptBlocks;
                    for (auto& block : previous.blocks) block.id = newId();
                    episode.scriptVersions.append(previous);
                }
                touched.insert(id);
            }
            if (type == QStringLiteral("scene_heading")) {
                if (text.trimmed().isEmpty()) {
                    *error = QStringLiteral("场景标题不能为空，请填写标题或改为其他类型。");
                    return false;
                }
                SceneDraft scene;
                scene.id = newId();
                scene.title = text;
                scene.sortOrder = static_cast<int>(episode.scenes.size());
                episode.scenes.append(scene);
                sceneIds[id] = scene.id;
            }
            ScriptBlockDraft block;
            block.id = newId();
            block.sceneId = sceneIds.value(id);
            block.blockType = type;
            block.text = text.isNull() ? QStringLiteral("") : text;
            block.sortOrder = static_cast<int>(episode.scriptBlocks.size());
            episode.scriptBlocks.append(block);
            row.insert("blockId", block.id);
            row.insert("sceneId", block.sceneId);
            episode.contentStatus = QStringLiteral("draft");
        }
        reportBlocks.append(QJsonObject::fromVariantMap(row));
    }
    if (touched.isEmpty()) {
        *error = QStringLiteral("请至少选择一个段落；无文字页可以人工录入后导入。");
        return false;
    }
    for (const auto& value : plan) {
        const auto item = value.toMap();
        const auto id = item.value("id").toString();
        if (item.value("new").toBool() && !touched.contains(id)) {
            *error = QStringLiteral("新增剧集没有采用的段落，请分配内容或移除空的分集计划。");
            return false;
        }
        auto& episode = next.episodes[targets.value(id)];
        QStringList parts;
        for (const auto& block : episode.scriptBlocks) parts.append(block.text);
        episode.scriptText = parts.join(QLatin1Char('\n'));
    }
    documents::ImportRecord record;
    record.id = input.id;
    record.episodeId = plan.first().toMap().value("id").toString();
    record.sourceName = input.sourceName;
    record.relativePath = relativeSourcePath;
    record.sha256 = input.sha256;
    record.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    record.reportJson = QString::fromUtf8(QJsonDocument(QJsonObject{{"version", 2},
        {"format", input.format}, {"mode", "append"}, {"targets", reportTargets},
        {"warnings", QJsonArray::fromVariantList(input.warnings)}, {"blocks", reportBlocks}})
        .toJson(QJsonDocument::Compact));
    next.documentImports.append(record);
    next.contentStatus = QStringLiteral("draft");
    *draft = next;
    return true;
}

} // 命名空间 sceneforge::project
