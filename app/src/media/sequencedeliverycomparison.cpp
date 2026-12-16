#include "sequenceformatinspector.h"
#include "../project/projectcontroller.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QUuid>
#include <algorithm>
#include <numeric>

namespace sceneforge::media {
namespace {
QVariantMap preferences(project::ProjectController* projects)
{
    if (projects->hasOpenProject()) return projects->deliveryPreferences();
    QSettings settings;
    return {{"customPresets", QJsonDocument::fromJson(settings.value("delivery/customPresets").toByteArray()).array().toVariantList()},
        {"disabledPresets", settings.value("delivery/disabledPresets").toStringList()}};
}
bool savePreferences(project::ProjectController* projects, QVariantMap values)
{
    if (values.contains("error")) return false;
    values.insert("disabledPresets", values.value("disabledPresets").toStringList());
    if (projects->hasOpenProject()) return projects->saveDeliveryPreferences(values);
    QSettings settings;
    settings.setValue("delivery/customPresets", QJsonDocument::fromVariant(values.value("customPresets")).toJson(QJsonDocument::Compact));
    settings.setValue("delivery/disabledPresets", values.value("disabledPresets")); settings.sync();
    return settings.status() == QSettings::NoError;
}
}
QVariantList SequenceFormatInspector::deliveryPresets() const
{
    const auto preset = [](const QString& id, const QString& label, int width, int height, int rate) {
        return QVariantMap{{"id", id}, {"label", label}, {"width", width}, {"height", height}, {"channels", 2},
            {"rateNumerator", rate}, {"rateDenominator", 1}};
    };
    QVariantList result{preset("portrait-30", QStringLiteral("竖屏 1080×1920 · 30 fps · 立体声"), 1080, 1920, 30),
        preset("landscape-25", QStringLiteral("横屏 1920×1080 · 25 fps · 立体声"), 1920, 1080, 25),
        preset("square-30", QStringLiteral("方形 1080×1080 · 30 fps · 立体声"), 1080, 1080, 30),
        preset("uhd-25", QStringLiteral("UHD 3840×2160 · 25 fps · 立体声"), 3840, 2160, 25),
        preset("landscape-30", QStringLiteral("通用横屏 1920×1080 · 30 fps"), 1920, 1080, 30),
        preset("uhd-portrait-30", QStringLiteral("2160 竖屏母版 2160×3840 · 30 fps"), 2160, 3840, 30),
        preset("uhd-landscape-30", QStringLiteral("2160 横屏母版 3840×2160 · 30 fps"), 3840, 2160, 30),
        preset("uhd-square-30", QStringLiteral("2160 方形母版 2160×2160 · 30 fps"), 2160, 2160, 30)};
    const auto platform = [&](const QString& id, const QString& name, const QString& region) {
        const QString scene = QStringLiteral("短视频；具体发布入口和内容类型待核实");
        const auto field = [&](const QString& key, const QString& label, const QString& value,
                               const QString& category, const QString& status, const QString& source) {
            return QVariantMap{{"key", key}, {"field", label}, {"value", value}, {"category", category},
                {"status", status}, {"region", region}, {"scene", scene},
                {"contentType", QStringLiteral("一般短视频；具体适用内容待核实")}, {"source", source},
                {"lastVerifiedAt", QString{}}, {"reviewAfter", QString{}}};
        };
        const QString baselineSource = QStringLiteral("SceneForge 产品建议 · RFC-007 §4.1；不是平台规则");
        QVariantList fields{
            field("aspectRatio", QStringLiteral("画幅"), QStringLiteral("9:16"), "product_suggestion", "产品建议", baselineSource),
            field("dimensions", QStringLiteral("画面尺寸"), QStringLiteral("1080×1920"), "product_suggestion", "产品建议", baselineSource),
            field("frameRate", QStringLiteral("帧率"), QStringLiteral("30 fps"), "product_suggestion", "产品建议", baselineSource),
            field("container", QStringLiteral("容器"), QStringLiteral("MP4"), "product_suggestion", "产品建议", baselineSource),
            field("videoCodec", QStringLiteral("视频编码"), QStringLiteral("H.264"), "product_suggestion", "产品建议", baselineSource),
            field("audioCodec", QStringLiteral("音频编码"), QStringLiteral("AAC · 48 kHz · 立体声"), "product_suggestion", "产品建议", baselineSource),
            field("duration", QStringLiteral("目标时长"), QStringLiteral("未知"), "unknown", "待核实", QStringLiteral("没有登记可确认的官方来源")),
            field("fileSize", QStringLiteral("文件大小"), QStringLiteral("未知"), "unknown", "待核实", QStringLiteral("没有登记可确认的官方来源")),
            field("subtitleSafeArea", QStringLiteral("字幕安全区"), QStringLiteral("未知"), "unknown", "待核实", QStringLiteral("没有登记可确认的官方来源")),
            field("aiLabel", QStringLiteral("文件标识"), QStringLiteral("需按 RFC-008 和已知来源信息核查；适用性可能无法判定"), "cross_rfc_dependency", "需按内容来源复核", QStringLiteral("RFC-008；未预设法律身份或平台规则"))
        };
        QVariantMap item = preset(id, name + QStringLiteral(" · 建议模板／官方规则待核实"), 1080, 1920, 30);
        item.insert("platform", name); item.insert("region", region); item.insert("scene", scene);
        item.insert("contentType", QStringLiteral("一般短视频；具体适用内容待核实"));
        item.insert("status", QStringLiteral("suggestion_template"));
        item.insert("statusLabel", QStringLiteral("建议模板；平台规则待核实"));
        item.insert("fields", fields);
        return item;
    };
    result.append(platform("douyin-cn", QStringLiteral("抖音"), QStringLiteral("中国")));
    result.append(platform("kuaishou-cn", QStringLiteral("快手"), QStringLiteral("中国")));
    result.append(platform("wechat-channels-cn", QStringLiteral("微信视频号"), QStringLiteral("中国")));
    result.append(platform("bilibili-cn", QStringLiteral("哔哩哔哩"), QStringLiteral("中国")));
    result.append(platform("tiktok-global", QStringLiteral("TikTok"), QStringLiteral("海外")));
    result.append(platform("youtube-shorts-global", QStringLiteral("YouTube Shorts"), QStringLiteral("海外")));
    result.append(platform("instagram-reels-global", QStringLiteral("Instagram Reels"), QStringLiteral("海外")));
    const auto stored = preferences(m_projects);
    for (const auto& value : stored.value("customPresets").toList()) {
        auto item = value.toMap();
        if (item.value("id").toString().startsWith("custom-") && item.value("width").toInt() >= 16
            && item.value("height").toInt() >= 16 && item.value("rateNumerator").toInt() > 0
            && item.value("rateDenominator").toInt() > 0 && item.value("channels").toInt() >= 1)
            result.append(item);
    }
    const auto disabled = stored.value("disabledPresets").toStringList();
    result.erase(std::remove_if(result.begin(), result.end(), [&](const QVariant& item) {
        return disabled.contains(item.toMap().value("id").toString());
    }), result.end());
    return result;
}

bool SequenceFormatInspector::setDeliveryPresetEnabled(const QString& presetId, bool enabled)
{
    const QStringList knownIds{"portrait-30", "landscape-25", "square-30", "uhd-25", "landscape-30",
        "uhd-portrait-30", "uhd-landscape-30", "uhd-square-30", "douyin-cn", "kuaishou-cn",
        "wechat-channels-cn", "bilibili-cn", "tiktok-global", "youtube-shorts-global", "instagram-reels-global"};
    if (presetId.isEmpty() || (!presetId.startsWith("custom-") && !knownIds.contains(presetId))) return false;
    auto stored = preferences(m_projects);
    auto disabled = stored.value("disabledPresets").toStringList();
    if (enabled) disabled.removeAll(presetId);
    else if (!disabled.contains(presetId)) disabled.append(presetId);
    stored.insert("disabledPresets", disabled);
    return savePreferences(m_projects, stored);
}

QString SequenceFormatInspector::saveCustomDeliveryPreset(const QString& presetId, const QString& label,
    const QVariantMap& format, const QString& region, const QString& scene, const QString& contentType)
{
    bool widthOk = false, heightOk = false, numeratorOk = false, denominatorOk = false, channelsOk = false;
    const int width = format.value("width").toInt(&widthOk), height = format.value("height").toInt(&heightOk);
    const int numerator = format.value("rateNumerator").toInt(&numeratorOk), denominator = format.value("rateDenominator").toInt(&denominatorOk);
    const int channels = format.value("channels").toInt(&channelsOk);
    if (label.trimmed().isEmpty() || label.size() > 120 || !widthOk || !heightOk || width < 16 || width > 8192
        || height < 16 || height > 8192 || !numeratorOk || !denominatorOk || numerator <= 0 || numerator > 240000
        || denominator <= 0 || denominator > 10000 || numerator > denominator * 240LL || !channelsOk || (channels != 1 && channels != 2)
        || region.trimmed().isEmpty() || region.size() > 120 || scene.trimmed().isEmpty() || scene.size() > 240
        || contentType.trimmed().isEmpty() || contentType.size() > 240) return {};
    QString id = presetId.startsWith("custom-") ? presetId : QStringLiteral("custom-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto stored = preferences(m_projects);
    QJsonArray custom = QJsonArray::fromVariantList(stored.value("customPresets").toList());
    QJsonArray next;
    for (const auto& value : custom) if (value.toObject().value(QStringLiteral("id")).toString() != id) next.append(value);
    QVariantList fields;
    const auto field = [&](const QString& key, const QString& name, const QString& value) {
        return QVariantMap{{"key", key}, {"field", name}, {"value", value}, {"category", "user_custom"},
            {"status", "用户自定义"}, {"region", region.trimmed()}, {"scene", scene.trimmed()},
            {"contentType", contentType.trimmed()}, {"source", "用户自定义；不是平台要求"},
            {"lastVerifiedAt", QString{}}, {"reviewAfter", QString{}}};
    };
    fields.append(field("aspectRatio", QStringLiteral("画幅"), QStringLiteral("%1:%2").arg(width / std::gcd(width, height)).arg(height / std::gcd(width, height))));
    fields.append(field("dimensions", QStringLiteral("画面尺寸"), QStringLiteral("%1×%2").arg(width).arg(height)));
    fields.append(field("frameRate", QStringLiteral("帧率"), QStringLiteral("%1/%2 fps").arg(numerator).arg(denominator)));
    fields.append(field("channels", QStringLiteral("声道数"), QString::number(channels)));
    for (const auto& entry : {qMakePair(QStringLiteral("container"), QStringLiteral("容器")),
             qMakePair(QStringLiteral("videoCodec"), QStringLiteral("视频编码")),
             qMakePair(QStringLiteral("audioCodec"), QStringLiteral("音频编码")),
             qMakePair(QStringLiteral("duration"), QStringLiteral("目标时长")),
             qMakePair(QStringLiteral("fileSize"), QStringLiteral("文件大小")),
             qMakePair(QStringLiteral("subtitleSafeArea"), QStringLiteral("字幕安全区")),
             qMakePair(QStringLiteral("aiLabel"), QStringLiteral("文件标识"))}) {
        const auto specified = format.value(entry.first).toString().trimmed();
        if (specified.size() > 1000) return {};
        if (!specified.isEmpty()) fields.append(field(entry.first, entry.second, specified));
        else fields.append(QVariantMap{{"key", entry.first}, {"field", entry.second}, {"value", QStringLiteral("未知")},
            {"category", "unknown"}, {"status", "待核实"}, {"region", region.trimmed()}, {"scene", scene.trimmed()},
            {"contentType", contentType.trimmed()}, {"source", QStringLiteral("未提供；需单独确认")},
            {"lastVerifiedAt", QString{}}, {"reviewAfter", QString{}}});
    }
    QVariantMap item{{"id", id}, {"label", label.trimmed()}, {"width", width}, {"height", height},
        {"channels", channels}, {"rateNumerator", numerator}, {"rateDenominator", denominator},
        {"status", "user_custom"}, {"statusLabel", "用户自定义；规则状态未核实"},
        {"region", region.trimmed()}, {"scene", scene.trimmed()}, {"contentType", contentType.trimmed()}, {"fields", fields}};
    next.append(QJsonObject::fromVariantMap(item));
    stored.insert("customPresets", next.toVariantList());
    return savePreferences(m_projects, stored) ? id : QString{};
}

void SequenceFormatInspector::restoreDeliveryPresets()
{
    auto stored = preferences(m_projects);
    stored.insert("disabledPresets", QStringList{}); savePreferences(m_projects, stored);
}

bool SequenceFormatInspector::importLegacyDeliveryPresets()
{
    if (!m_projects->hasOpenProject()) return false;
    auto stored = preferences(m_projects);
    if (stored.contains("error")) return false;
    QSettings settings;
    auto custom = stored.value("customPresets").toList();
    const auto legacy = QJsonDocument::fromJson(settings.value("delivery/customPresets").toByteArray()).array();
    for (const auto& value : legacy) {
        const auto item = value.toObject().toVariantMap();
        const auto id = item.value("id").toString();
        if (!id.startsWith("custom-")) continue;
        if (std::none_of(custom.cbegin(), custom.cend(), [&](const auto& existing) { return existing.toMap().value("id") == id; }))
            custom.append(item);
    }
    auto disabled = stored.value("disabledPresets").toStringList();
    for (const auto& id : settings.value("delivery/disabledPresets").toStringList())
        if (!disabled.contains(id)) disabled.append(id);
    stored.insert("customPresets", custom); stored.insert("disabledPresets", disabled);
    return savePreferences(m_projects, stored);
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
    const auto fields = preset.value("fields").toList();
    for (const auto& value : fields) {
        const auto field = value.toMap();
        const QString evidence = QStringLiteral("%1 · %2 · %3 · 场景：%4 · 内容：%5 · 来源：%6 · 核实：%7 · 复核：%8")
            .arg(field.value("category").toString(), field.value("status").toString(), field.value("region").toString(),
                 field.value("scene").toString(), field.value("contentType").toString(), field.value("source").toString(),
                 field.value("lastVerifiedAt").toString().isEmpty() ? QStringLiteral("无") : field.value("lastVerifiedAt").toString(),
                 field.value("reviewAfter").toString().isEmpty() ? QStringLiteral("无") : field.value("reviewAfter").toString());
        rows.append(QVariantMap{{"field", field.value("field")}, {"before", QStringLiteral("当前成片需单独检查")},
            {"after", field.value("value")}, {"different", false}, {"impact", evidence},
            {"category", field.value("category")}, {"status", field.value("status")},
            {"source", field.value("source")}, {"region", field.value("region")}, {"scene", field.value("scene")},
            {"contentType", field.value("contentType")}, {"lastVerifiedAt", field.value("lastVerifiedAt")},
            {"reviewAfter", field.value("reviewAfter")}});
    }
    return {{"ready", true}, {"label", preset.value("label")}, {"rows", rows},
        {"status", preset.value("statusLabel", QStringLiteral("产品建议"))},
        {"note", QStringLiteral("交付准备建议，不代表平台要求，也不保证审核通过；未知字段不会报告为已满足。")}};
}
} // 命名空间 sceneforge::media
