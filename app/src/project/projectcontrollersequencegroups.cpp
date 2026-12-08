#include "projectcontroller.h"
#include "sequencegroups.h"
#include "editsequencediff.h"
#include "sequenceorigins.h"
#include "sequenceinputs.h"
#include "sequencesubtitles.h"
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
const EditSequenceDraft* sequenceOf(const ProjectDraft& draft, const QString& version)
{ for (const auto& sequence : draft.editSequences) if (sequence.versionId == version) return &sequence; return nullptr; }
QString versionOf(const QVariantMap& baseline) { return baseline.value("sequence").toMap().value("versionId").toString(); }
QString episodeTitle(const ProjectDraft& draft, const QString& id)
{ for (const auto& episode : draft.episodes) if (episode.id == id) return episode.title; return QStringLiteral("原分集缺失"); }
QVariantList references(const ProjectDraft& draft)
{
    QVariantList result;
    for (const auto& item : draft.bibleItems) if (item.itemType == "character")
        result.append(QVariantMap{{"id", item.id}, {"kind", "character"}, {"name", item.name}});
    for (const auto& episode : draft.episodes) {
        for (const auto& scene : episode.scenes) result.append(QVariantMap{{"id", scene.id}, {"kind", "scene"}, {"name", episode.title + " · " + scene.title}});
        for (const auto& shot : episode.shots) result.append(QVariantMap{{"id", shot.id}, {"kind", "shot"}, {"name", episode.title + " · " + shot.title}});
    }
    return result;
}
QVariantList uses(const ProjectDraft& draft, const QString& unitId)
{
    QVariantList result;
    for (const auto& sequence : draft.editSequences) for (const auto& group : sequence.groups) if (group.unitId == unitId)
        result.append(QVariantMap{{"versionId", sequence.versionId}, {"versionName", sequence.name}, {"groupId", group.id},
            {"groupName", group.name}, {"episodeId", sequence.episodeId}, {"episodeTitle", episodeTitle(draft, sequence.episodeId)},
            {"language", sequence.language}, {"members", group.memberIds.size()}});
    return result;
}
bool reusePlan(const ProjectDraft& draft, const QVariantMap& baseline, const QString& sourceVersion, const QString& groupId,
    const QString& firstFrame, EditSequenceDraft* output, QStringList* notices, QString* error)
{
    const auto* source = sequenceOf(draft, sourceVersion); const auto* target = sequenceOf(draft, versionOf(baseline));
    bool ok = false; const auto frame = firstFrame.toLongLong(&ok);
    if (!source || !target || !ok || QString::number(frame) != firstFrame) {
        if (error) *error = QStringLiteral("来源、目标或复用起始帧无效，请重新读取并输入非负整数帧。"); return false;
    }
    if (!reuseSequenceGroup(*source, groupId, *target, frame, output, notices, error)
        || !validateSequenceSubtitleWorkload(draft, *output, error)) return false;
    notices->prepend(QStringLiteral("来源：%1 · %2 · %3；目标：%4 · %5 · %6。")
        .arg(episodeTitle(draft, source->episodeId), source->language, source->name,
            episodeTitle(draft, target->episodeId), target->language, target->name));
    // 单元可能已被多次转用，不能只看来源版本的语言就推断全部成员语言。
    for (const auto& link : output->subtitleBindings) {
        if (std::any_of(target->subtitleBindings.cbegin(), target->subtitleBindings.cend(), [&](const auto& before) { return before.id == link.id; })) continue;
        for (const auto& track : draft.subtitleTracks) if (track.id == link.trackId
            && (track.episodeId != target->episodeId || track.language != target->language)) {
            const auto message = QStringLiteral("复用字幕实际来自“%1”，语言“%2”；需在字幕关联中核对后确认新位置，正文保持独立。")
                .arg(episodeTitle(draft, track.episodeId), track.language);
            if (!notices->contains(message)) notices->append(message);
        }
    }
    return true;
}
}
QVariantMap ProjectController::editSequenceGroups(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    const auto* sequence = sequenceOf(draft, versionOf(baseline));
    if (!sequence) return {{"ready", false}, {"error", QStringLiteral("请先选择剪辑版本。")}};
    QVariantList groups, members, reusable;
    const auto sources = references(draft);
    for (const auto& group : sequence->groups) {
        auto label = group.sourceId.isEmpty() ? QStringLiteral("未绑定来源") : QStringLiteral("原来源已缺失");
        for (const auto& value : sources) { const auto source = value.toMap(); if (source.value("kind") == group.kind && source.value("id") == group.sourceId) label = source.value("name").toString(); }
        groups.append(QVariantMap{{"id", group.id}, {"unitId", group.unitId}, {"name", group.name}, {"kind", group.kind},
            {"sourceId", group.sourceId}, {"sourceLabel", label}, {"memberIds", group.memberIds}, {"uses", uses(draft, group.unitId)}});
    }
    const auto addMember = [&](const QString& id, const QString& name, const QString& type) {
        // 按现有稳定关系给出分组选择依据，不根据名字猜测镜头、场次或角色。
        QVariantList origins;
        for (const auto& value : sequenceContentOrigins(draft, *sequence, id).value("entries").toList()) {
            const auto origin = value.toMap(); const auto kind = origin.value("kind").toString();
            if (origin.value("available").toBool() && (kind == "shot" || kind == "scene" || kind == "bible"))
                origins.append(QVariantMap{{"kind", kind == "bible" ? QStringLiteral("character") : kind}, {"id", origin.value("id")}});
        }
        members.append(QVariantMap{{"id", id}, {"name", name}, {"type", type}, {"origins", origins}});
    };
    const auto assetName = [&](const QString& id) { for (const auto& asset : draft.mediaAssets) if (asset.id == id) return asset.sourceName; return QStringLiteral("原素材缺失"); };
    for (const auto& track : sequence->videoTracks) for (const auto& clip : track.clips)
        addMember(clip.id, QStringLiteral("%1 · %2 · 第 %3 帧").arg(track.name, assetName(clip.source.assetId)).arg(clip.startFrame), "video");
    for (const auto& track : sequence->audioTracks) for (const auto& clip : track.clips)
        addMember(clip.id, QStringLiteral("%1 · %2 · 第 %3 采样").arg(track.name, assetName(clip.source.assetId)).arg(clip.startSample), "audio");
    for (const auto& link : sequence->subtitleBindings) addMember(link.id, QStringLiteral("字幕关联 · 第 %1 采样").arg(link.startSample), "subtitle");
    for (const auto& track : sequence->graphicTracks) for (const auto& clip : track.clips)
        addMember(clip.id, track.name + QStringLiteral(" · ") + clip.name, "graphic");
    for (const auto& version : draft.editSequences)
        for (const auto& group : version.groups) if (!group.memberIds.isEmpty()) reusable.append(QVariantMap{
            {"versionId", version.versionId}, {"groupId", group.id}, {"episodeId", version.episodeId}, {"language", version.language},
            {"label", episodeTitle(draft, version.episodeId) + " · " + version.language + " · " + version.name + " · " + group.name}, {"members", group.memberIds.size()}});
    return {{"ready", true}, {"groups", groups}, {"members", members}, {"references", sources}, {"reusable", reusable}};
}
bool ProjectController::saveEditSequenceGroup(const QVariantMap& baseline, const QString& groupId, const QVariantMap& values, bool confirmed)
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!confirmed || !captureEditSequence(baseline, &info, &draft, &error)) { setError(error.isEmpty() ? QStringLiteral("请确认分组的关联版本范围。") : error); return false; }
    const auto* original = sequenceOf(draft, versionOf(baseline)); if (!original) return false;
    if (values.keys() != QStringList{"kind", "memberIds", "name", "sourceId"}
        || values.value("kind").metaType().id() != QMetaType::QString || values.value("name").metaType().id() != QMetaType::QString
        || values.value("sourceId").metaType().id() != QMetaType::QString
        || (values.value("memberIds").metaType().id() != QMetaType::QVariantList && values.value("memberIds").metaType().id() != QMetaType::QStringList)) {
        setError(QStringLiteral("分组字段或成员类型无效。")); return false;
    }
    auto sequence = *original;
    auto found = std::find_if(sequence.groups.begin(), sequence.groups.end(), [&](const auto& group) { return group.id == groupId; });
    if (!groupId.isEmpty() && found == sequence.groups.end()) { setError(QStringLiteral("该分组已不存在。")); return false; }
    SequenceContentGroup group;
    if (found != sequence.groups.end()) group = *found;
    else { group.id = QUuid::createUuid().toString(QUuid::WithoutBraces); group.unitId = QUuid::createUuid().toString(QUuid::WithoutBraces); }
    const auto previousKind = group.kind, previousSource = group.sourceId;
    group.name = values.value("name").toString().trimmed(); group.kind = values.value("kind").toString(); group.sourceId = values.value("sourceId").toString(); group.memberIds.clear();
    for (const auto& value : values.value("memberIds").toList()) {
        if (value.metaType().id() != QMetaType::QString) { setError(QStringLiteral("成员身份必须为文本。")); return false; }
        group.memberIds.append(value.toString());
    }
    if (!group.sourceId.isEmpty() && (group.kind != previousKind || group.sourceId != previousSource)) {
        bool known = false;
        for (const auto& value : references(draft)) { const auto source = value.toMap(); if (source.value("kind") == group.kind && source.value("id") == group.sourceId) known = true; }
        if (!known) { setError(QStringLiteral("所选角色、场次或镜头不存在，未创建虚假的来源关联。")); return false; }
    }
    if (found == sequence.groups.end()) sequence.groups.append(group); else *found = group;
    return commitEditSequence(baseline, sequence, QStringLiteral("分组已保存；同一单元在其他版本中的独立内容保持不变。"));
}
bool ProjectController::removeEditSequenceGroup(const QVariantMap& baseline, const QString& groupId, bool confirmed)
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!confirmed || !captureEditSequence(baseline, &info, &draft, &error)) { setError(error.isEmpty() ? QStringLiteral("请确认解散分组，成员片段保留。") : error); return false; }
    const auto* original = sequenceOf(draft, versionOf(baseline)); if (!original) return false;
    auto sequence = *original;
    if (sequence.groups.removeIf([&](const auto& group) { return group.id == groupId; }) != 1) { setError(QStringLiteral("分组已不存在。")); return false; }
    return commitEditSequence(baseline, sequence, QStringLiteral("分组已解散，成员片段及素材保留。"));
}
QVariantMap ProjectController::previewReuseEditSequenceGroup(const QVariantMap& baseline, const QString& sourceVersionId, const QString& groupId, const QString& firstFrame) const
{
    ProjectInfo info; ProjectDraft draft; QString error; EditSequenceDraft candidate; QStringList notices;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !reusePlan(draft, baseline, sourceVersionId, groupId, firstFrame, &candidate, &notices, &error)) return {{"ready", false}, {"error", error}};
    auto checked = draft;
    for (auto& sequence : checked.editSequences) if (sequence.versionId == candidate.versionId) sequence = candidate;
    SequenceInputPlan inputs;
    if (!collectSequenceInputs(checked, candidate.versionId, &inputs, &error)) notices.append(QStringLiteral("素材登记需要复核：") + error);
    else for (const auto& issue : inputs.issues) if (!notices.contains(issue.message)) notices.append(issue.message);
    notices.append(QStringLiteral("本次仅复制编辑关系，未读取原文件；复用成功不代表素材可播放，实际预览仍会核验原件。"));
    return {{"ready", true}, {"notices", notices}, {"changes", compareSequenceContents(*sequenceOf(draft, versionOf(baseline)), candidate)}};
}
bool ProjectController::applyReuseEditSequenceGroup(const QVariantMap& baseline, const QString& sourceVersionId, const QString& groupId, const QString& firstFrame, bool confirmed)
{
    ProjectInfo info; ProjectDraft draft; QString error; EditSequenceDraft candidate; QStringList notices;
    if (!confirmed || !captureEditSequence(baseline, &info, &draft, &error) || !reusePlan(draft, baseline, sourceVersionId, groupId, firstFrame, &candidate, &notices, &error)) {
        setError(error.isEmpty() ? QStringLiteral("请先检查复用范围并确认。") : error); return false;
    }
    return commitEditSequence(baseline, candidate, QStringLiteral("内容单元已复制到当前版本，其他单元实例保持独立。"));
}
} // 命名空间 sceneforge::project
