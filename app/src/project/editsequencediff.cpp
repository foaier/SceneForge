#include "editsequencediff.h"
#include "editsequencecodec.h"
#include "sequencegroups.h"
#include "sequencetransitionwindow.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QCryptographicHash>
#include <QSet>
#include <algorithm>

namespace sceneforge::project {
namespace {
struct Field { QString label, value; };
using Fields = QMap<QString, Field>;
QString name(const QString& key)
{
    static const QMap<QString, QString> names{
        {"automation", "声音自动化"}, {"envelope", "声音包络"}, {"balance", "左右平衡"},
        {"fadeIn", "声音淡入"}, {"fadeOut", "声音淡出"}, {"offsetSamples", "内容采样偏移"},
        {"sourceAnchor", "自动化原素材零点"}, {"sample", "内容采样位置"},
        {"firstSample", "起点采样"}, {"endSample", "终点采样（不含）"},
        {"style", "字幕样式"}, {"background", "字幕背景色"},
        {"animation", "动画"}, {"offset", "已裁去内容时间"}, {"time", "内容局部时间"},
        {"videoTransitions", "画面转场"}, {"leftClipId", "前一片段"}, {"rightClipId", "后一片段"},
        {"before", "切点前时长"}, {"after", "切点后时长"}, {"transitionState", "转场可用状态"}, {"transitionRange", "转场播放范围"},
        {"retime", "时间重映射"}, {"reverse", "倒放"}, {"freezeFrame", "定格原素材帧"},
        {"effects", "画面效果"}, {"enabled", "启用"}, {"firstFrame", "原素材作用起帧"}, {"endFrame", "原素材作用终帧（不含）"},
        {"motion", "运动轨迹"}, {"offsetX", "水平修偏比例"}, {"offsetY", "垂直修偏比例"}, {"zoom", "边缘放大倍数"}, {"radius", "处理半径"},
        {"mask", "遮罩形状"}, {"contours", "轮廓"}, {"points", "顶点坐标"}, {"inverted", "反选遮罩"}, {"feather", "羽化比例"}, {"strength", "整体强度"},
        {"keyRed", "背景取色红色分量"}, {"keyGreen", "背景取色绿色分量"}, {"keyBlue", "背景取色蓝色分量"},
        {"similarity", "颜色容差"}, {"softness", "颜色边缘过渡"}, {"edge", "前景收缩／扩展比例"}, {"spill", "背景主色溢出削减"},
        {"mode", "适配或混合方式"}, {"parameters", "效果参数"}, {"keys", "关键帧"}, {"frame", "原素材帧号"},
        {"value", "参数值"}, {"interpolation", "到下一帧的插值"}, {"scaleX", "水平缩放"}, {"scaleY", "垂直缩放"},
        {"rotation", "旋转角度"}, {"left", "左侧裁去比例"}, {"right", "右侧裁去比例"}, {"top", "上侧裁去比例"}, {"bottom", "下侧裁去比例"},
        {"name", "名称"}, {"language", "语言"}, {"width", "宽度"}, {"height", "高度"}, {"frameRate", "帧率"}, {"locked", "锁定保护"},
        {"syncGroups", "同步关系"}, {"referenceId", "同步参照"}, {"linked", "移动联动"}, {"members", "同步成员"},
        {"multicamGroups", "多机位设置"}, {"multicam", "机位选择"}, {"syncGroupId", "关联同步组"},
        {"audioId", "同步声音"}, {"outputTrackId", "输出画面轨"}, {"cameraIds", "机位来源列表"}, {"cameraId", "所选机位"}, {"groupId", "所属多机位组"},
        {"contentId", "内容身份"}, {"sourceKey", "已确认来源"}, {"timeline", "同步时间线基准"},
        {"productionRecords", "制作状态"}, {"targetKind", "关联类型"}, {"targetId", "关联身份"}, {"targetName", "场次或镜头"},
        {"status", "进度"}, {"note", "说明"}, {"basisDigest", "核对依据"}, {"replacements", "替代素材登记"},
        {"graphicTracks", "图形轨道"}, {"text", "标题正文"}, {"fontFamily", "字体"}, {"fontSize", "字号比例"},
        {"color", "颜色"}, {"alignment", "对齐"}, {"bold", "粗体"}, {"x", "水平位置"}, {"y", "垂直位置"}, {"start", "起点"}, {"end", "终点"},
        {"image", "图片来源与显示"}, {"referenceId", "视觉参考"}, {"allowUntaggedSRgb", "允许未知色彩按 sRGB 解释"}, {"opacity", "不透明度"},
        {"annotations", "标记与待办"}, {"groups", "内容分组"}, {"unitId", "复用单元身份"}, {"sourceId", "分组来源"}, {"memberIds", "成员身份"},
        {"kind", "类型"}, {"title", "标题"}, {"body", "说明"},
        {"completed", "已完成"}, {"position", "精确时间"},
        {"numerator", "分子"}, {"denominator", "分母"}, {"sampleRate", "采样率"}, {"channels", "声道数"},
        {"timelineFrames", "时间线占用帧数"}, {"videoTracks", "画面轨道"},
        {"timingReference", "换帧率边界基准"},
        {"window", "播放选区"}, {"first", "选区入点"}, {"last", "选区出点（不含）"}, {"sourceHandles", "使用原件余量"},
        {"samplingOrigin", "原取样起点"}, {"durationRate", "原取样时间基准帧率"}, {"durationFrames", "原取样时长帧数"},
        {"audioTracks", "声音轨道"}, {"subtitleBindings", "字幕映射"}, {"clips", "片段"}, {"source", "素材来源"},
        {"sourceIn", "源入点"}, {"sourceOut", "源出点（不含）"}, {"startFrame", "序列起始帧"}, {"startSample", "序列起始采样"},
        {"sourceRate", "源帧率"}, {"sourceFrameCount", "源总帧数"}, {"sourceSampleRate", "源采样率"},
        {"sourceSampleCount", "源总采样数"}, {"muted", "静音"}, {"visible", "显示"}, {"gainDb", "增益 dB"},
        {"shotId", "镜头身份"}, {"dialogueId", "对白身份"}, {"soundCueId", "声音条目"}, {"candidateId", "声音候选"},
        {"assetId", "素材身份"}, {"sha256", "原件摘要"}, {"probeRevisionId", "探测修订"}, {"streamIndex", "媒体流"},
        {"trackId", "字幕轨身份"}, {"trackRevisionId", "字幕修订"}, {"timelineDigest", "字幕时间依据"},
        {"origin", "复用来源范围"}, {"episodeId", "分集身份"},
        {"sourceInMilliseconds", "字幕源入点毫秒"}, {"sourceOutMilliseconds", "字幕源出点毫秒"}};
    return names.value(key, key);
}
void flatten(const QJsonValue& value, const QString& path, const QString& label, media::FrameRate rate, Fields* fields)
{
    if (value.isObject()) {
        const auto object = value.toObject();
        // 精确边界以完整时间显示，避免用户只能看到无单位的“分子变了”。
        if (object.size() == 2 && object["numerator"].isString() && object["denominator"].isString()) {
            const media::FrameBoundary boundary{object["numerator"].toString().toLongLong(), object["denominator"].toString().toLongLong()};
            if (media::validFrameBoundary(boundary)) {
                fields->insert(path, {label, QStringLiteral("第 %1 帧（精确时间 %2/%3 秒）")
                    .arg(media::frameAtBoundary(boundary, rate)).arg(boundary.numerator).arg(boundary.denominator)});
                return;
            }
        }
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (it.key() == "id") continue;
            flatten(it.value(), path + '/' + it.key(), label.isEmpty() ? name(it.key()) : label + QStringLiteral(" / ") + name(it.key()), rate, fields);
        }
    } else if (value.isArray()) {
        const auto values = value.toArray();
        for (qsizetype index = 0; index < values.size(); ++index) {
            const auto id = values[index].toObject().value("id").toString();
            const auto key = path + QStringLiteral(" [%1]").arg(id.isEmpty() ? QString::number(index + 1) : id);
            const auto title = values[index].toObject().value("name").toString(values[index].toObject().value("title").toString());
            const auto display = label + QStringLiteral(" · ") + (title.isEmpty() ? QStringLiteral("第 %1 项").arg(index + 1) : title);
            fields->insert(key + "/order", {display + QStringLiteral(" / 顺序"), QString::number(index + 1)});
            flatten(values[index], key, display, rate, fields);
        }
    } else {
        fields->insert(path, {label, value.isString() ? value.toString() : value.isBool() ? (value.toBool() ? QStringLiteral("是") : QStringLiteral("否"))
            : QString::number(value.toDouble(), 'g', 17)});
    }
}
Fields fields(const EditSequenceDraft& sequence)
{
    QByteArray bytes;
    if (!encodeEditSequence(sequence, &bytes, nullptr)) return {};
    auto object = QJsonDocument::fromJson(bytes).object();
    object.insert("channels", sequence.channels);
    QJsonArray tracks;
    const auto originalTracks = object.value("videoTracks").toArray();
    for (qsizetype t = 0; t < sequence.videoTracks.size(); ++t) {
        auto track = originalTracks[t].toObject(); auto clips = track.value("clips").toArray();
        for (qsizetype c = 0; c < sequence.videoTracks[t].clips.size(); ++c) {
            auto clip = clips[c].toObject();
            if (clip["multicam"].isNull()) clip.remove("multicam");
            if (clip["retime"].isNull()) clip.remove("retime");
            auto effects = clip["effects"].toArray();
            for (qsizetype e=0;e<effects.size();++e) {
                auto effect = effects[e].toObject(); const auto motion = effect["motion"].toObject();
                if (!motion.isEmpty()) {
                    // 逐帧观测由专用检查视图呈现；差异列表保留范围、丢失状态和完整记录身份，避免数十万条原始字段淹没确认。
                    const auto observations = motion["observations"].toArray(); const auto last = observations.last().toObject();
                    const auto digest = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(motion).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex().left(12));
                    effect["motion"] = QStringLiteral("%1；原素材 [%2, %3)；已定位 %4 帧；%5；分析尺寸 %6×%7；记录 %8")
                        .arg(motion["kind"] == "camera" ? QStringLiteral("相机运动") : QStringLiteral("对象区域"))
                        .arg(motion["firstFrame"].toInteger()).arg(motion["endFrame"].toInteger())
                        .arg(observations.size()-(last["located"].toBool() ? 0 : 1))
                        .arg(motion["complete"].toBool() ? QStringLiteral("全部定位") : QStringLiteral("第 %1 帧丢失：%2").arg(last["frame"].toInteger()).arg(last["reason"].toString()))
                        .arg(motion["width"].toInt()).arg(motion["height"].toInt()).arg(digest);
                } else if (effect.contains("motion")) effect["motion"] = QStringLiteral("尚未分析");
                effects[e] = effect;
            }
            if (!effects.isEmpty()) clip["effects"] = effects;
            clip.insert("timelineFrames", sequenceVideoFrameCount(sequence.videoTracks[t].clips[c], sequence.frameRate));
            clip.remove("timing");
            const auto& timing = sequence.videoTracks[t].clips[c].timing;
            clip.insert("timingReference", timing
                ? QStringLiteral("起点 %1/%2 秒；时长 %3 帧（%4/%5 fps）")
                    .arg(timing->start.numerator).arg(timing->start.denominator).arg(timing->durationFrames)
                    .arg(timing->durationRate.numerator).arg(timing->durationRate.denominator)
                : QStringLiteral("当前帧率下的边界"));
            clips[c] = clip;
        }
        track.insert("clips", clips); tracks.append(track);
    }
    object.insert("videoTracks", tracks);
    auto subtitles = object.value("subtitleBindings").toArray();
    for (qsizetype i = 0; i < subtitles.size(); ++i) {
        auto link = subtitles[i].toObject(); link.insert("visible", sequence.subtitleBindings[i].visible);
        if (link["style"].isNull()) link.remove("style");
        const auto& origin = sequence.subtitleBindings[i].origin;
        link.insert("origin", QJsonObject{{"episodeId", origin ? origin->episodeId : sequence.episodeId},
            {"language", origin ? origin->language : sequence.language}});
        subtitles[i] = link;
    }
    object.insert("subtitleBindings", subtitles);
    auto audioTracks = object["audioTracks"].toArray();
    for (qsizetype t = 0; t < audioTracks.size(); ++t) {
        auto track = audioTracks[t].toObject();
        if (track["automation"].isNull()) track.remove("automation");
        auto clips = track["clips"].toArray();
        for (qsizetype c = 0; c < clips.size(); ++c) {
            auto clip = clips[c].toObject();
            if (clip["automation"].isNull()) clip.remove("automation");
            clips[c] = clip;
        }
        track["clips"] = clips; audioTracks[t] = track;
    }
    object["audioTracks"] = audioTracks;
    QJsonArray annotations;
    for (const auto& item : sequence.annotations) annotations.append(QJsonObject{
        {"id", item.id}, {"kind", item.kind == "todo" ? QStringLiteral("待办") : item.kind == "note" ? QStringLiteral("注释") : QStringLiteral("时间标记")},
        {"title", item.title}, {"body", item.body}, {"completed", item.completed},
        {"position", QStringLiteral("%1/%2 秒").arg(item.position.numerator).arg(item.position.denominator)}});
    object.insert("annotations", annotations);
    auto groups = object.value("groups").toArray();
    for (qsizetype i = 0; i < groups.size(); ++i) { auto group = groups[i].toObject(); group["kind"] = sequenceGroupKindName(sequence.groups[i].kind); groups[i] = group; }
    object.insert("groups", groups);
    if (!object.contains("syncGroups")) object.insert("syncGroups", QJsonArray{});
    if (!object.contains("multicamGroups")) object.insert("multicamGroups", QJsonArray{});
    QJsonArray transitions;
    for (const auto& value : sequence.videoTransitions) {
        SequenceTransitionWindow window; QString error;
        const auto valid = resolveSequenceTransitionWindow(sequence, value, &window, &error);
        const auto duration = [&](media::FrameBoundary time) {
            return QStringLiteral("%1 帧（精确时长 %2/%3 秒）")
                .arg(media::frameAtBoundary(time, sequence.frameRate)).arg(time.numerator).arg(time.denominator);
        };
        transitions.append(QJsonObject{{"id", value.id}, {"name", value.name}, {"kind", value.kind}, {"enabled", value.enabled},
            {"leftClipId", value.leftClipId}, {"rightClipId", value.rightClipId}, {"before", duration(value.before)}, {"after", duration(value.after)},
            {"transitionState", valid ? QStringLiteral("来源范围可用") : error},
            {"transitionRange", valid ? QStringLiteral("第 %1 至 %2 帧（终点不含）").arg(window.firstFrame).arg(window.endFrame) : QStringLiteral("待重新选择")}});
    }
    object.insert("videoTransitions", transitions);
    auto production = object.value("productionRecords").toArray();
    for (qsizetype i = 0; i < production.size(); ++i) {
        auto record = production[i].toObject(); record["status"] = sequenceProductionStatusName(record["status"].toString());
        record["targetKind"] = record["targetKind"] == "scene" ? QStringLiteral("场次") : QStringLiteral("镜头");
        record["name"] = record["targetName"]; production[i] = record;
    }
    object.insert("productionRecords", production);
    if (!object.contains("graphicTracks")) object.insert("graphicTracks", QJsonArray{});
    for (const auto* type : {"videoTracks", "audioTracks", "graphicTracks", "subtitleBindings"}) {
        auto entries = object[type].toArray();
        for (qsizetype i = 0; i < entries.size(); ++i) {
            auto entry = entries[i].toObject(); entry["locked"] = sequence.lockedIds.contains(entry["id"].toString());
            if (entry.contains("clips")) {
                auto clips = entry["clips"].toArray();
                for (qsizetype c = 0; c < clips.size(); ++c) {
                    auto clip = clips[c].toObject(); clip["locked"] = sequence.lockedIds.contains(clip["id"].toString());
                    if (clip["window"].isNull()) clip.remove("window");
                    else if (clip["window"].isObject()) {
                        auto window = clip["window"].toObject();
                        if (window.contains("origin")) window["samplingOrigin"] = window.take("origin");
                        clip["window"] = window;
                    }
                    clips[c] = clip;
                }
                entry["clips"] = clips;
            }
            entries[i] = entry;
        }
        object[type] = entries;
    }
    object.remove("lockedIds");
    for (const auto key : {"formatVersion", "sequenceId", "versionId", "revisionId", "episodeId", "parentVersionId"}) object.remove(key);
    Fields result; flatten(object, {}, {}, sequence.frameRate, &result); return result;
}
}
QVariantList compareSequenceContents(const EditSequenceDraft& before, const EditSequenceDraft& after)
{
    const auto left = fields(before), right = fields(after);
    auto keys = left.keys(); for (const auto& key : right.keys()) if (!left.contains(key)) keys.append(key);
    std::sort(keys.begin(), keys.end());
    QVariantList result;
    for (const auto& key : keys) if (!left.contains(key) || !right.contains(key) || left.value(key).value != right.value(key).value)
        result.append(QVariantMap{{"field", right.contains(key) ? right.value(key).label : left.value(key).label}, {"objectPath", key},
            {"before", left.contains(key) ? left.value(key).value : QStringLiteral("（不存在）")},
            {"after", right.contains(key) ? right.value(key).value : QStringLiteral("（不存在）")}});
    return result;
}
} // 命名空间 sceneforge::project
