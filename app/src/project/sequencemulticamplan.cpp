#include "sequencemulticamplan.h"
#include "sequencemulticam.h"
#include "sequenceassembly.h"
#include "sequencecliprange.h"
#include "sequencelocks.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool condition, const QString& message)
{ if (!condition) throw std::invalid_argument(message.toUtf8().toStdString()); }
QString identity(const EditSequenceDraft& sequence, const SequenceMulticamRequest& request, const QString& purpose)
{
    const QJsonObject key{{"revision", sequence.revisionId}, {"purpose", purpose}, {"name", request.name},
        {"sync", request.syncGroupId}, {"audio", request.audioId}, {"cameras", QJsonArray::fromStringList(request.cameraIds)}};
    return QUuid::createUuidV5(QUuid(sequence.versionId), QJsonDocument(key).toJson(QJsonDocument::Compact)).toString(QUuid::WithoutBraces);
}
void selectCamera(EditSequenceDraft* result, const SequenceMulticamGroup& group, const QString& cameraId,
    qint64 first, qint64 end, QStringList* notices)
{
    const auto state = sequenceMulticamState(*result, group);
    check(state.ready, state.message);
    check(group.cameraIds.contains(cameraId) && first >= state.firstFrame && end <= state.endFrame && end > first,
        QStringLiteral("请选择本组机位和共同可播放区间内的非空选段（出点不含）。"));
    const SequenceVideoClip* camera = nullptr;
    for (const auto& track : result->videoTracks) for (const auto& clip : track.clips) if (clip.id == cameraId) camera = &clip;
    check(camera != nullptr, QStringLiteral("原机位片段已不存在。"));
    SequenceAssemblyPlan assembly; QString error;
    const SequenceAssemblyRequest request{"overwrite", cameraId, group.outputTrackId, {},
        first - camera->startFrame, end - first, first, false, {}};
    if (!planSequenceAssembly(*result, request, &assembly, &error)) check(false, error);
    for (auto& track : assembly.sequence.videoTracks) for (auto& clip : track.clips)
        if (clip.id == assembly.placedClipId) clip.multicam = SequenceMulticamOrigin{group.id, cameraId};
    *result = std::move(assembly.sequence); notices->append(assembly.notices);
    notices->append(QStringLiteral("选段保持原机位的取样时间；区间外切点和声音不变。请预览检查切换点与声音同步。"));
}
}
bool planSequenceMulticam(const EditSequenceDraft& sequence, const SequenceMulticamRequest& request,
    SequenceMulticamPlan* output, QString* error)
{
    if (error) error->clear();
    if (!output || &output->sequence == &sequence || !validateEditSequence(sequence, error)) return false;
    try {
        const bool create = request.operation == "create", select = request.operation == "select";
        const bool rename = request.operation == "rename", remove = request.operation == "remove";
        check(create || select || rename || remove, QStringLiteral("多机位操作无效。"));
        check(create || (request.syncGroupId.isEmpty() && request.audioId.isEmpty() && request.cameraIds.isEmpty()),
            QStringLiteral("已建立的机位与同步来源不能在选段时替换，请重新建立关系。"));
        check(select ? !request.cameraId.isEmpty() : request.cameraId.isEmpty() && request.firstFrame == 0 && request.endFrame == 0,
            QStringLiteral("本次多机位操作的机位或选段参数无效。"));
        check(create || rename || request.name.isEmpty(), QStringLiteral("本次操作不能同时修改多机位名称。"));
        auto result = sequence; QStringList notices;
        auto found = std::find_if(result.multicamGroups.begin(), result.multicamGroups.end(), [&](const auto& group) { return group.id == request.groupId; });
        check(create ? request.groupId.isEmpty() : found != result.multicamGroups.end(), QStringLiteral("多机位关系已不存在或创建身份无效。"));
        QString groupId;
        if (create) {
            SequenceMulticamGroup group{identity(sequence, request, "group"), request.name.trimmed(), request.syncGroupId,
                request.audioId, identity(sequence, request, "output-track"), request.cameraIds};
            result.multicamGroups.append(group);
            result.videoTracks.append({group.outputTrackId, group.name, true, {}});
            if (!validateEditSequence(result, error)) return false;
            const auto state = sequenceMulticamState(result, group); check(state.ready, state.message);
            selectCamera(&result, group, group.cameraIds.first(), state.firstFrame, state.endFrame, &notices);
            groupId = group.id;
            notices.prepend(QStringLiteral("新建 %1 路多机位及独立输出轨，首先使用机位 1 覆盖共同区间 %2–%3 帧。")
                .arg(group.cameraIds.size()).arg(state.firstFrame).arg(state.endFrame));
        } else {
            groupId = found->id;
            if (select) { const auto group = *found; selectCamera(&result, group, request.cameraId, request.firstFrame, request.endFrame, &notices); }
            else if (rename) { found->name = request.name.trimmed(); notices.append(QStringLiteral("只修改多机位关系名称，片段及轨道名称独立保留。")); }
            else {
                result.multicamGroups.erase(found);
                for (auto& track : result.videoTracks) for (auto& clip : track.clips)
                    if (clip.multicam && clip.multicam->groupId == groupId) clip.multicam.reset();
                notices.append(QStringLiteral("移除多机位关系；已有输出片段和原素材保留为独立内容，同步基准仍可在同步关系中查看。"));
            }
        }
        if (!validateEditSequence(result, error) || !validateSequenceLockedEdit(sequence, result, error)) return false;
        *output = {std::move(result), std::move(notices), groupId}; return true;
    } catch (const std::exception& failure) { if (error) *error = QString::fromUtf8(failure.what()); return false; }
}
} // 命名空间 sceneforge::project
