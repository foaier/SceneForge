#include "mediaimpactcontext.h"

#include <QHash>

#include <algorithm>

namespace sceneforge::project {
namespace {

QString mediaTypeLabel(const QString& mediaType)
{
    if (mediaType == QStringLiteral("video")) return QStringLiteral("视频");
    if (mediaType == QStringLiteral("audio")) return QStringLiteral("声音");
    if (mediaType == QStringLiteral("subtitle")) return QStringLiteral("字幕");
    return QStringLiteral("媒体");
}

QString usageLabel(const QString& usage)
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("picture"), QStringLiteral("画面素材")},
        {QStringLiteral("video_reference"), QStringLiteral("视频参考")},
        {QStringLiteral("dialogue"), QStringLiteral("对白")},
        {QStringLiteral("narration"), QStringLiteral("旁白")},
        {QStringLiteral("sound_effect"), QStringLiteral("音效")},
        {QStringLiteral("music"), QStringLiteral("音乐")},
        {QStringLiteral("ambience"), QStringLiteral("环境声")},
        {QStringLiteral("audio_other"), QStringLiteral("其他声音")},
        {QStringLiteral("subtitle"), QStringLiteral("字幕")},
        {QStringLiteral("subtitle_reference"), QStringLiteral("字幕参考")}
    };
    return labels.value(usage, usage);
}

} // 匿名命名空间

void appendLinkedMediaReviewContext(StoryImpactDraft* impact,
                                    const ShotDraft& shot,
                                    const ProjectDraft& project)
{
    if (impact == nullptr || shot.mediaAssets.isEmpty()) return;

    QStringList assets;
    for (const ShotMediaLinkDraft& link : shot.mediaAssets) {
        const auto asset = std::find_if(project.mediaAssets.cbegin(), project.mediaAssets.cend(),
            [&link](const MediaAssetDraft& item) { return item.id == link.assetId; });
        if (asset == project.mediaAssets.cend()) continue;
        assets.append(QStringLiteral("%1「%2」（用途：%3）")
                          .arg(mediaTypeLabel(asset->mediaType), asset->sourceName,
                               usageLabel(link.usage)));
    }
    if (assets.isEmpty()) return;

    const QString marker = QStringLiteral("关联媒体素材待复核：");
    if (!impact->changeSummary.contains(marker)) {
        impact->changeSummary += QStringLiteral("；相关关联媒体素材也请一并复核");
    }
    if (!impact->evidence.contains(marker)) {
        if (!impact->evidence.isEmpty()) impact->evidence += QLatin1Char('\n');
        impact->evidence += marker + assets.join(QStringLiteral("、"));
    }
}

} // namespace sceneforge::project
