#include "sequencesubtitleoverlaycodec.h"
#include "../project/sequencesubtitlestylecodec.h"
#include <stdexcept>

namespace sceneforge::media {
namespace {
void check(bool ok) { if (!ok) throw std::invalid_argument("字幕合成快照字段无效。"); }
QJsonObject object(const QJsonValue& value,const QStringList& keys)
{ check(value.isObject()); const auto data = value.toObject(); check(data.keys() == keys); return data; }
QString text(const QJsonObject& object,const char* key)
{ check(object[key].isString()); return object[key].toString(); }
qint64 integer(const QJsonObject& object,const char* key)
{
    const auto source = text(object,key); bool ok = false; const auto value = source.toLongLong(&ok);
    check(ok && QString::number(value) == source); return value;
}
}
QJsonArray sequenceSubtitleOverlaysJson(const QList<SequenceSubtitleOverlay>& overlays)
{
    QJsonArray result;
    for (const auto& overlay : overlays) {
        QJsonArray cues;
        for (const auto& cue : overlay.cues) cues.append(QJsonObject{{"segmentId",cue.segmentId},{"text",cue.text},
            {"firstSample",QString::number(cue.firstSample)},{"endSample",QString::number(cue.endSample)},
            {"contentOffsetSamples",QString::number(cue.contentOffsetSamples)}});
        result.append(QJsonObject{{"bindingId",overlay.bindingId},{"style",project::sequenceSubtitleStyleJson(overlay.style)},{"cues",cues}});
    }
    return result;
}
QList<SequenceSubtitleOverlay> readSequenceSubtitleOverlays(const QJsonValue& value)
{
    check(value.isArray() && value.toArray().size() <= 128); QList<SequenceSubtitleOverlay> result; qsizetype count = 0;
    for (const auto& item : value.toArray()) {
        const auto data = object(item,{"bindingId","cues","style"});
        check(data["cues"].isArray()); const auto cues = data["cues"].toArray();
        count += cues.size(); check(count <= 10000);
        SequenceSubtitleOverlay overlay; overlay.bindingId = text(data,"bindingId"); overlay.style = project::readSequenceSubtitleStyle(data["style"]);
        for (const auto& entry : cues) {
            const auto cue = object(entry,{"contentOffsetSamples","endSample","firstSample","segmentId","text"});
            overlay.cues.append({text(cue,"segmentId"),text(cue,"text"),integer(cue,"firstSample"),integer(cue,"endSample"),integer(cue,"contentOffsetSamples")});
        }
        result.append(std::move(overlay));
    }
    QString error;
    if (!validateSequenceSubtitleOverlays(result,&error)) throw std::invalid_argument(error.toStdString());
    return result;
}
}
