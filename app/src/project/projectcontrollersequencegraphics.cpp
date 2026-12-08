#include "projectcontroller.h"
#include "editsequencecodec.h"
#include "sequencegraphiccodec.h"
#include "sequenceimageinputs.h"
#include "sequencegraphictiming.h"
#include <exception>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
QVariantMap ProjectController::editSequenceGraphics(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == baseline["sequence"].toMap()["versionId"].toString()) {
        auto tracks = sequenceGraphicsJson(sequence.graphicTracks).toVariantList();
        for (qsizetype t = 0; t < tracks.size(); ++t) {
            auto track = tracks[t].toMap(); auto clips = track["clips"].toList();
            for (qsizetype c = 0; c < clips.size(); ++c) {
                auto clip = clips[c].toMap(); const auto& source = sequence.graphicTracks[t].clips[c];
                clip.insert("firstFrame", qint64(media::frameAtBoundary(source.start, sequence.frameRate)));
                clip.insert("endFrame", qint64(media::frameAtBoundary(source.end, sequence.frameRate))); clips[c] = clip;
            }
            track["clips"] = clips; tracks[t] = track;
        }
        QVariantList images;
        for (const auto& episode : draft.episodes) for (const auto& ref : episode.visualReferences) {
            qsizetype index = 0;
            for (const auto& value : ref.assets) {
                ++index; const auto asset = value.toMap();
                const auto status = asset["status"].toString();
                images.append(QVariantMap{{"referenceId", ref.id}, {"assetId", asset["id"]}, {"sha256", asset["sha256"]},
                    {"label", QStringLiteral("%1 · %2 · 图片 %3（%4）").arg(episode.title, ref.title).arg(index).arg(status == "accepted" ? QStringLiteral("已采用")
                        : status == "archived" ? QStringLiteral("已归档") : status == "rejected" ? QStringLiteral("已拒绝") : QStringLiteral("备选"))},
                    {"detail", QStringLiteral("来源：%1\n授权：%2\n%3").arg(asset["source"].toString(),
                        asset["rightsStatus"] == "owned" ? QStringLiteral("自有") : asset["rightsStatus"] == "licensed" ? QStringLiteral("已获授权") : QStringLiteral("待确认"), asset["rightsNote"].toString())}});
            }
        }
        return {{"ready", true}, {"tracks", tracks}, {"images", images}, {"fonts", qobject_cast<QGuiApplication*>(QCoreApplication::instance()) ? QFontDatabase::families() : QStringList{}}};
    }
    return {{"ready", false}, {"error", QStringLiteral("剪辑版本已不存在。")}};
}
bool ProjectController::saveEditSequenceGraphic(const QVariantMap& baseline, const QString& trackId,
    const QString& clipId, const QVariantMap& values)
{
    EditSequenceDraft sequence; QString error; ProjectInfo info; ProjectDraft draft;
    if (!captureEditSequence(baseline, &info, &draft, &error)) { setError(error); return false; }
    if (!decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline["sequence"].toMap())).toJson(), &sequence, &error)) { setError(error); return false; }
    QStringList keys{"alignment", "bold", "color", "end", "fontFamily", "fontSize", "height", "kind", "mode", "name", "start", "text", "width", "x", "y"};
    if (values["kind"] == "image") { keys.append("image"); keys.sort(); }
    const QStringList numbers{"fontSize", "height", "width", "x", "y"};
    if (values.keys() != keys) { setError(QStringLiteral("图形字段不完整或包含未知字段。")); return false; }
    for (const auto& key : keys) {
        const auto value = values[key];
        const bool valid = key == "image" ? value.metaType().id() == QMetaType::QVariantMap : key == "bold" ? value.metaType().id() == QMetaType::Bool : numbers.contains(key)
            ? (value.metaType().id() == QMetaType::Double || value.metaType().id() == QMetaType::Int || value.metaType().id() == QMetaType::LongLong)
                && std::isfinite(value.toDouble()) : value.metaType().id() == QMetaType::QString;
        if (!valid) { setError(QStringLiteral("图形内容、位置或样式的字段类型无效。")); return false; }
    }
    auto track = std::find_if(sequence.graphicTracks.begin(), sequence.graphicTracks.end(), [&](const auto& t) { return t.id == trackId; });
    if (track == sequence.graphicTracks.end()) { setError(QStringLiteral("目标图形轨已不存在。")); return false; }
    auto found = std::find_if(track->clips.begin(), track->clips.end(), [&](const auto& c) { return c.id == clipId; });
    if (!clipId.isEmpty() && found == track->clips.end()) { setError(QStringLiteral("标题或图形已不存在。")); return false; }
    SequenceGraphicClip clip = found == track->clips.end() ? SequenceGraphicClip{} : *found;
    if (clip.id.isEmpty()) clip.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    for (const auto* key : {"start", "end"}) {
        const auto parsed = convertSequencePosition(values[key].toString(), sequence.frameRate.numerator, sequence.frameRate.denominator, values["mode"].toString(), "frames");
        if (!parsed["ok"].toBool()) { setError(parsed["error"].toString()); return false; }
        auto& boundary = QString::fromLatin1(key) == "start" ? clip.start : clip.end;
        const auto frame = parsed["frame"].toLongLong();
        if (found == track->clips.end() || frame != media::frameAtBoundary(boundary, sequence.frameRate)) boundary = media::frameBoundary(frame, sequence.frameRate);
    }
    if (found != track->clips.end() && clip.animation) {
        try {
            // 两端等量移动是移位，保留动画相位；改变长度则按裁剪保留内容时间。
            if (media::subtractFrameBoundaries(clip.end,clip.start) != media::subtractFrameBoundaries(found->end,found->start)) {
                const auto first = clip.start, last = clip.end; clip.start = found->start; clip.end = found->end;
                trimSequenceGraphic(&clip,first,last);
            }
        } catch (const std::exception& failure) { setError(QString::fromUtf8(failure.what())); return false; }
    }
    clip.name = values["name"].toString().trimmed(); clip.kind = values["kind"].toString();
    clip.x = values["x"].toDouble(); clip.y = values["y"].toDouble(); clip.width = values["width"].toDouble(); clip.height = values["height"].toDouble();
    clip.color = values["color"].toString().trimmed().toUpper(); clip.text = values["text"].toString(); clip.fontFamily = values["fontFamily"].toString();
    clip.fontSize = values["fontSize"].toDouble(); clip.bold = values["bold"].toBool(); clip.alignment = values["alignment"].toString();
    clip.image.reset();
    if (clip.kind == "image") {
        const auto data = values["image"].toMap();
        bool valid = data.keys() == QStringList{"allowUntaggedSRgb", "assetId", "opacity", "referenceId", "sha256"};
        for (const auto* key : {"assetId", "referenceId", "sha256"}) valid = valid && data[key].metaType().id() == QMetaType::QString;
        const auto type = data["opacity"].metaType().id();
        valid = valid && data["allowUntaggedSRgb"].metaType().id() == QMetaType::Bool
            && (type == QMetaType::Double || type == QMetaType::Int || type == QMetaType::LongLong) && std::isfinite(data["opacity"].toDouble());
        if (!valid) { setError(QStringLiteral("图片来源或显示参数不完整，未保存。")); return false; }
        clip.image = SequenceImageSource{data["referenceId"].toString(), data["assetId"].toString(), data["sha256"].toString(), data["allowUntaggedSRgb"].toBool(), data["opacity"].toDouble()};
        QVariantMap asset;
        if (!resolveSequenceImage(draft, *clip.image, &asset, &error)) { setError(error); return false; }
    }
    if (found == track->clips.end()) track->clips.append(clip); else *found = clip;
    return commitEditSequence(baseline, sequence, QStringLiteral("标题与图形已保存，可通过共同预览核对实际叠加结果。"));
}
} // 命名空间 sceneforge::project
