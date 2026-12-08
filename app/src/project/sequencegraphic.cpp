#include "sequencegraphic.h"
#include "../media/frametime.h"
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
bool sequenceGraphicsUseFonts(const QList<SequenceGraphicTrack>& tracks)
{
    for (const auto& track : tracks) if (track.visible) for (const auto& clip : track.clips) if (clip.kind == "text") return true;
    return false;
}
bool validateSequenceGraphics(const QList<SequenceGraphicTrack>& tracks, media::FrameRate rate,
    QSet<QString>* identities, qsizetype* clipCount, QString* error)
{
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!identities || !clipCount || tracks.size() > 128) return fail(QStringLiteral("图形轨校验上下文或数量无效。"));
    const auto add = [&](const QString& id) {
        const auto uuid = QUuid::fromString(id);
        if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id || identities->contains(id)) return false;
        identities->insert(id); return true;
    };
    const auto text = [](const QString& value, int maximum) { return !value.trimmed().isEmpty() && value.size() <= maximum && !value.contains(QChar::Null); };
    const auto bounded = [](double value, double low, double high) { return std::isfinite(value) && value >= low && value <= high; };
    const auto maximum = media::FrameTime(rate).maximumFrame();
    for (const auto& track : tracks) {
        if (!add(track.id) || !text(track.name, 200)) return fail(QStringLiteral("图形轨身份或名称无效。"));
        QList<QPair<qint64, qint64>> intervals;
        for (const auto& clip : track.clips) {
            if (++*clipCount > 10000 || !add(clip.id) || !text(clip.name, 200)
                || !QStringList{"text", "rectangle", "ellipse", "image"}.contains(clip.kind)
                || !media::validFrameBoundary(clip.start) || !media::validFrameBoundary(clip.end)
                || clip.start.numerator < 0 || clip.end.numerator <= 0
                || !bounded(clip.x, -2, 2) || !bounded(clip.y, -2, 2)
                || !bounded(clip.width, .001, 4) || !bounded(clip.height, .001, 4)
                || clip.color.size() != 9 || !clip.color.startsWith('#')
                || std::any_of(clip.color.cbegin() + 1, clip.color.cend(), [](QChar c) {
                    return !((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'));
                })) return fail(QStringLiteral("标题或图形的身份、类型、时间、位置、尺寸或颜色无效。"));
            if (clip.kind == "text") {
                if (!text(clip.text, 4000) || !text(clip.fontFamily, 200) || !bounded(clip.fontSize, .005, 1)
                    || !QStringList{"left", "center", "right"}.contains(clip.alignment))
                    return fail(QStringLiteral("标题正文、字体、字号比例或对齐方式无效。"));
            } else if (!clip.text.isEmpty() || !clip.fontFamily.isEmpty() || clip.fontSize != .08 || clip.bold || clip.alignment != "center")
                return fail(QStringLiteral("形状不能携带未使用的标题参数。"));
            if ((clip.kind == "image") != clip.image.has_value()) return fail(QStringLiteral("图片片段必须明确关联原图，其他图形不能携带图片来源。"));
            if (clip.image) {
                const auto& source = *clip.image;
                const auto uuid = [](const QString& id) { const QUuid value(id); return !value.isNull() && value.toString(QUuid::WithoutBraces) == id; };
                if (!uuid(source.referenceId) || !uuid(source.assetId) || source.sha256.size() != 64
                    || std::any_of(source.sha256.cbegin(), source.sha256.cend(), [](QChar c) { return !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')); })
                    || !bounded(source.opacity, 0, 1) || clip.color != "#FFFFFFFF")
                    return fail(QStringLiteral("图片来源身份、摘要或透明度无效，图片不能携带形状颜色。"));
            }
            const auto first = media::frameAtBoundary(clip.start, rate), last = media::frameAtBoundary(clip.end, rate);
            if (first < 0 || last <= first || last > maximum) return fail(QStringLiteral("图形范围须至少占一个当前帧且不超过 24 小时。"));
            if (clip.animation) {
                if (!validateGraphicAnimation(*clip.animation,error)) return false;
                // 连同片段末端检查精确内容时间，避免直到播放最后一帧才发现溢出。
                GraphicAnimationPose pose;
                if (!evaluateGraphicAnimation(*clip.animation,media::subtractFrameBoundaries(clip.end,clip.start),&pose,error)) return false;
            }
            intervals.append({first, last});
        }
        std::sort(intervals.begin(), intervals.end());
        for (qsizetype i = 1; i < intervals.size(); ++i) if (intervals[i].first < intervals[i - 1].second)
            return fail(QStringLiteral("同一图形轨的片段重叠；叠加内容请放在不同图形轨。"));
    }
    return true;
}
} // 命名空间 sceneforge::project
