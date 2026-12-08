#include "sequencegraphiccodec.h"
#include "graphicanimationcodec.h"
#include <QJsonObject>
#include <cmath>
#include <stdexcept>

namespace sceneforge::project {
namespace {
void check(bool condition) { if (!condition) throw std::runtime_error("invalid sequence graphics"); }
QJsonObject object(const QJsonValue& value, const QStringList& keys) {
    check(value.isObject()); const auto result = value.toObject(); check(result.keys() == keys); return result;
}
QString string(const QJsonObject& value, const char* key) { check(value[key].isString()); return value[key].toString(); }
double number(const QJsonObject& value, const char* key) { check(value[key].isDouble() && std::isfinite(value[key].toDouble())); return value[key].toDouble(); }
media::FrameBoundary boundary(const QJsonValue& value) {
    const auto data = object(value, {"denominator", "numerator"});
    const auto exact = [&](const char* key) { const auto s = string(data, key); bool ok = false; const auto n = s.toLongLong(&ok); check(ok && QString::number(n) == s); return n; };
    return {exact("numerator"), exact("denominator")};
}
QJsonObject boundaryJson(media::FrameBoundary value) { return {{"numerator", QString::number(value.numerator)}, {"denominator", QString::number(value.denominator)}}; }
}
QJsonArray sequenceGraphicsJson(const QList<SequenceGraphicTrack>& tracks)
{
    QJsonArray result;
    for (const auto& track : tracks) {
        QJsonArray clips;
        for (const auto& c : track.clips) {
            QJsonObject item{{"id", c.id}, {"name", c.name}, {"kind", c.kind},
            {"start", boundaryJson(c.start)}, {"end", boundaryJson(c.end)}, {"x", c.x}, {"y", c.y}, {"width", c.width}, {"height", c.height},
            {"color", c.color}, {"text", c.text}, {"fontFamily", c.fontFamily}, {"fontSize", c.fontSize}, {"bold", c.bold}, {"alignment", c.alignment}};
            if (c.image) item["image"] = QJsonObject{{"referenceId", c.image->referenceId}, {"assetId", c.image->assetId},
                {"sha256", c.image->sha256}, {"allowUntaggedSRgb", c.image->allowUntaggedSRgb}, {"opacity", c.image->opacity}};
            if (c.animation) item["animation"] = graphicAnimationJson(*c.animation);
            clips.append(item);
        }
        result.append(QJsonObject{{"id", track.id}, {"name", track.name}, {"visible", track.visible}, {"clips", clips}});
    }
    return result;
}
QList<SequenceGraphicTrack> readSequenceGraphics(const QJsonArray& tracks, bool imagesAllowed, bool animationAllowed)
{
    check(tracks.size() <= 128); QList<SequenceGraphicTrack> result; qsizetype count = 0;
    for (const auto& value : tracks) {
        const auto t = object(value, {"clips", "id", "name", "visible"}); check(t["visible"].isBool() && t["clips"].isArray());
        SequenceGraphicTrack track{string(t, "id"), string(t, "name"), t["visible"].toBool(), {}};
        for (const auto& v : t["clips"].toArray()) {
            check(++count <= 10000);
            QStringList fields{"alignment", "bold", "color", "end", "fontFamily", "fontSize", "height", "id", "kind", "name", "start", "text", "width", "x", "y"};
            const bool image = imagesAllowed && v.toObject()["kind"] == "image";
            if (image) { fields.append("image"); fields.sort(); }
            const bool animated = animationAllowed && v.toObject().contains("animation");
            if (animated) { fields.append("animation"); fields.sort(); }
            const auto c = object(v, fields);
            check(c["bold"].isBool()); SequenceGraphicClip clip;
            clip.id = string(c, "id"); clip.name = string(c, "name"); clip.kind = string(c, "kind");
            clip.start = boundary(c["start"]); clip.end = boundary(c["end"]);
            clip.x = number(c, "x"); clip.y = number(c, "y"); clip.width = number(c, "width"); clip.height = number(c, "height");
            clip.color = string(c, "color"); clip.text = string(c, "text"); clip.fontFamily = string(c, "fontFamily");
            clip.fontSize = number(c, "fontSize"); clip.bold = c["bold"].toBool(); clip.alignment = string(c, "alignment");
            if (image) {
                const auto data = object(c["image"], {"allowUntaggedSRgb", "assetId", "opacity", "referenceId", "sha256"});
                check(data["allowUntaggedSRgb"].isBool());
                clip.image = SequenceImageSource{string(data, "referenceId"), string(data, "assetId"), string(data, "sha256"),
                    data["allowUntaggedSRgb"].toBool(), number(data, "opacity")};
            }
            if (animated) clip.animation = readGraphicAnimation(c["animation"]);
            track.clips.append(clip);
        }
        result.append(track);
    }
    return result;
}
} // 命名空间 sceneforge::project
