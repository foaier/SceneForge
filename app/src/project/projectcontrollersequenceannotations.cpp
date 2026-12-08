#include "projectcontroller.h"
#include "editsequencecodec.h"
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool read(const QVariantMap& baseline, EditSequenceDraft* sequence)
{ return decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline.value("sequence").toMap())).toJson(), sequence, nullptr); }
}
QVariantMap ProjectController::editSequenceAnnotations(const QVariantMap& baseline) const
{
    ProjectInfo info; ProjectDraft draft; EditSequenceDraft sequence; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error) || !read(baseline, &sequence))
        return {{"ready", false}, {"error", error.isEmpty() ? QStringLiteral("请先选择剪辑版本。") : error}};
    auto annotations = sequence.annotations;
    // 同一帧内保留原插入次序，列表查看不改变保存的内容和历史。
    std::stable_sort(annotations.begin(), annotations.end(), [&](const auto& a, const auto& b) {
        return media::frameAtBoundary(a.position, sequence.frameRate) < media::frameAtBoundary(b.position, sequence.frameRate);
    });
    QVariantList items;
    for (const auto& item : annotations) {
        const auto frame = media::frameAtBoundary(item.position, sequence.frameRate);
        const auto timecode = convertSequencePosition(QString::number(frame), sequence.frameRate.numerator,
            sequence.frameRate.denominator, "frames", "ndf");
        items.append(QVariantMap{{"id", item.id}, {"kind", item.kind}, {"title", item.title}, {"body", item.body},
            {"completed", item.completed}, {"frame", qint64(frame)}, {"timecode", timecode.value("text")}});
    }
    return {{"ready", true}, {"items", items}};
}
bool ProjectController::saveEditSequenceAnnotation(const QVariantMap& baseline, const QString& annotationId, const QVariantMap& values)
{
    EditSequenceDraft sequence;
    if (!read(baseline, &sequence)) { setError(QStringLiteral("请先选择有效剪辑版本。")); return false; }
    const QStringList keys{"body", "completed", "kind", "mode", "position", "title"};
    if (values.keys() != keys || values.value("completed").metaType().id() != QMetaType::Bool) {
        setError(QStringLiteral("标记字段或完成状态无效，原记录保持不变。")); return false;
    }
    for (const auto& key : keys) if (key != "completed" && values.value(key).metaType().id() != QMetaType::QString) {
        setError(QStringLiteral("标记的内容和时间输入必须为文本。")); return false;
    }
    const auto position = convertSequencePosition(values.value("position").toString(), sequence.frameRate.numerator,
        sequence.frameRate.denominator, values.value("mode").toString(), "frames");
    if (!position.value("ok").toBool()) { setError(position.value("error").toString()); return false; }
    auto found = std::find_if(sequence.annotations.begin(), sequence.annotations.end(), [&](const auto& item) { return item.id == annotationId; });
    if (!annotationId.isEmpty() && found == sequence.annotations.end()) { setError(QStringLiteral("这条标记已不存在，请重新读取。")); return false; }
    SequenceAnnotation item;
    if (found != sequence.annotations.end()) item = *found;
    else item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto frame = position.value("frame").toLongLong();
    // 只改标题或状态时保留换帧率前的精确位置，不能用显示取整反写时间基准。
    if (found == sequence.annotations.end() || frame != media::frameAtBoundary(item.position, sequence.frameRate))
        item.position = media::frameBoundary(frame, sequence.frameRate);
    item.kind = values.value("kind").toString(); item.title = values.value("title").toString().trimmed();
    item.body = values.value("body").toString(); item.completed = values.value("completed").toBool();
    if (found == sequence.annotations.end()) sequence.annotations.append(item); else *found = item;
    return commitEditSequence(baseline, sequence, QStringLiteral("标记与待办已保存，仅影响当前剪辑版本。"));
}
bool ProjectController::removeEditSequenceAnnotation(const QVariantMap& baseline, const QString& annotationId, bool confirmed)
{
    EditSequenceDraft sequence;
    if (!confirmed || !read(baseline, &sequence)) { setError(QStringLiteral("请确认删除所选标记。")); return false; }
    if (sequence.annotations.removeIf([&](const auto& item) { return item.id == annotationId; }) != 1) {
        setError(QStringLiteral("这条标记已不存在。")); return false;
    }
    return commitEditSequence(baseline, sequence, QStringLiteral("标记已删除，可从剪辑历史撤销。"));
}
} // 命名空间 sceneforge::project
