#include "sequenceformatinspector.h"
#include "../project/projectcontroller.h"
#include <numeric>

namespace sceneforge::media {
QVariantList SequenceFormatInspector::deliveryPresets() const
{
    const auto preset = [](const QString& id, const QString& label, int width, int height, int rate) {
        return QVariantMap{{"id", id}, {"label", label}, {"width", width}, {"height", height}, {"channels", 2},
            {"rateNumerator", rate}, {"rateDenominator", 1}};
    };
    return {preset("portrait-30", QStringLiteral("竖屏 1080×1920 · 30 fps · 立体声"), 1080, 1920, 30),
        preset("landscape-25", QStringLiteral("横屏 1920×1080 · 25 fps · 立体声"), 1920, 1080, 25),
        preset("square-30", QStringLiteral("方形 1080×1080 · 30 fps · 立体声"), 1080, 1080, 30),
        preset("uhd-25", QStringLiteral("UHD 3840×2160 · 25 fps · 立体声"), 3840, 2160, 25)};
}
QVariantMap SequenceFormatInspector::compareDelivery(const QVariantMap& baseline, const QVariantMap& values, const QString& presetId) const
{
    const auto preview = m_projects->previewEditSequenceFormat(baseline, values);
    if (!preview.value("ready").toBool()) return preview;
    QVariantMap preset;
    for (const auto& candidate : deliveryPresets()) if (candidate.toMap().value("id").toString() == presetId) preset = candidate.toMap();
    if (preset.isEmpty()) return {{"ready", false}, {"error", QStringLiteral("所选交付参考规格不存在。")}};
    const auto target = preview.value("target").toMap(); QVariantList rows;
    const auto add = [&](const QString& field, const QString& before, const QString& after, const QString& impact) {
        rows.append(QVariantMap{{"field", field}, {"before", before}, {"after", after}, {"different", before != after},
            {"impact", before == after ? QStringLiteral("一致") : impact}});
    };
    const auto aspect = [](const QVariantMap& format) {
        const int width = format.value("width").toInt(), height = format.value("height").toInt(), divisor = std::gcd(width, height);
        return QStringLiteral("%1:%2").arg(width / divisor).arg(height / divisor);
    };
    const auto rate = [](const QVariantMap& format) { return QStringLiteral("%1/%2 fps").arg(format.value("rateNumerator").toInt()).arg(format.value("rateDenominator").toInt()); };
    add(QStringLiteral("宽度"), target.value("width").toString(), preset.value("width").toString(), QStringLiteral("需要缩放；放大不增加原始细节。"));
    add(QStringLiteral("高度"), target.value("height").toString(), preset.value("height").toString(), QStringLiteral("需要缩放；放大不增加原始细节。"));
    add(QStringLiteral("显示画幅"), aspect(target), aspect(preset), QStringLiteral("需要选择留边或重新构图，检查主体和字幕位置。"));
    add(QStringLiteral("帧率"), rate(target), rate(preset), QStringLiteral("需要帧率转换并复核切点与运动流畅度。"));
    add(QStringLiteral("声道数"), target.value("channels").toString(), preset.value("channels").toString(), QStringLiteral("需要声道转换并试听，声道数变化不代表空间信息增加。"));
    return {{"ready", true}, {"label", preset.value("label")}, {"rows", rows},
        {"note", QStringLiteral("通用交付参考，不代表任何平台当前强制要求；此处仅作对照，不修改版本或执行导出。")}};
}
} // 命名空间 sceneforge::media
