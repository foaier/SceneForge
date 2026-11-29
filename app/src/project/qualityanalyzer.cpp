#include "qualityanalyzer.h"

#include <QCryptographicHash>
#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace sceneforge::project {
namespace {

struct DurationEstimate {
    double seconds = 0.0;
};

struct SceneEstimate {
    QString id;
    QString title;
    double seconds = 0.0;
};

bool isCjk(QChar character)
{
    const ushort value = character.unicode();
    return (value >= 0x3400 && value <= 0x4DBF)
           || (value >= 0x4E00 && value <= 0x9FFF)
           || (value >= 0xF900 && value <= 0xFAFF)
           || (value >= 0x3040 && value <= 0x30FF)
           || (value >= 0xAC00 && value <= 0xD7AF);
}

int cjkCharacterCount(const QString& text)
{
    int count = 0;
    for (QChar character : text) {
        if (isCjk(character)) {
            ++count;
        }
    }
    return count;
}

int latinWordCount(const QString& text)
{
    static const QRegularExpression words(QStringLiteral("[A-Za-z0-9]+(?:['’][A-Za-z]+)?"));
    int count = 0;
    auto matches = words.globalMatch(text);
    while (matches.hasNext()) {
        matches.next();
        ++count;
    }
    return count;
}

double estimateTextSeconds(const QString& text, bool spoken)
{
    const int cjkCharacters = cjkCharacterCount(text);
    const int latinWords = latinWordCount(text);
    const double cjkRate = spoken ? 4.5 : 6.0;
    const double latinRate = 2.5;
    const int pauses = text.count(QRegularExpression(QStringLiteral("[,，。！？!?；;：:]")));
    return (static_cast<double>(cjkCharacters) / cjkRate)
           + (static_cast<double>(latinWords) / latinRate)
           + (static_cast<double>(pauses) * (spoken ? 0.18 : 0.1));
}

DurationEstimate estimateBlocks(const QList<ScriptBlockDraft>& blocks,
                                const QString& sceneId = {})
{
    DurationEstimate result;
    for (const ScriptBlockDraft& block : blocks) {
        if (!sceneId.isEmpty() && block.sceneId != sceneId) {
            continue;
        }
        const QString content = block.text.trimmed();
        if (content.isEmpty()) {
            continue;
        }
        if (block.blockType == QStringLiteral("dialogue")
            || block.blockType == QStringLiteral("narration")
            || block.blockType == QStringLiteral("voice_over")) {
            result.seconds += estimateTextSeconds(content, true);
        } else if (block.blockType == QStringLiteral("action")
                   || block.blockType == QStringLiteral("scene_description")) {
            result.seconds += estimateTextSeconds(content, false) + 1.5;
        } else if (block.blockType == QStringLiteral("unstructured_text")) {
            result.seconds += estimateTextSeconds(content, true) * 0.65
                              + estimateTextSeconds(content, false) * 0.35;
        }
    }
    return result;
}

QString formatDuration(double seconds)
{
    const int rounded = qMax(0, qRound(seconds));
    const int minutes = rounded / 60;
    const int remainingSeconds = rounded % 60;
    if (minutes == 0) {
        return QStringLiteral("%1 秒").arg(remainingSeconds);
    }
    return QStringLiteral("%1 分 %2 秒").arg(minutes).arg(remainingSeconds, 2, 10, QLatin1Char('0'));
}

QVariantMap estimateMap(const DurationEstimate& estimate, const QString& targetText)
{
    QVariantMap result;
    result.insert(QStringLiteral("available"), estimate.seconds > 0.0);
    result.insert(QStringLiteral("seconds"), qRound(estimate.seconds));
    result.insert(QStringLiteral("lowerSeconds"), qMax(0, qFloor(estimate.seconds * 0.7)));
    result.insert(QStringLiteral("upperSeconds"), qCeil(estimate.seconds * 1.3));
    result.insert(QStringLiteral("display"), estimate.seconds > 0.0
                      ? formatDuration(estimate.seconds) : QStringLiteral("暂无可估算正文"));
    result.insert(QStringLiteral("rangeDisplay"), estimate.seconds > 0.0
                      ? formatDuration(estimate.seconds * 0.7) + QStringLiteral("–")
                            + formatDuration(estimate.seconds * 1.3)
                      : QStringLiteral("—"));
    result.insert(QStringLiteral("basis"), QStringLiteral(
        "对白按中文约 4.5 字/秒、英文约 2.5 词/秒估算；动作与场景描述按文本长度并加每段 1.5 秒。"
        "范围按估算值上下浮动 30%，未计入表演停顿、镜头时长、音乐和剪辑节奏。"));
    result.insert(QStringLiteral("uncertainty"), QStringLiteral("仅供规划，实际成片时长可能明显不同。"));
    result.insert(QStringLiteral("targetText"), targetText);
    return result;
}

bool parseDuration(const QString& value, int* minimumSeconds, int* maximumSeconds)
{
    const QString text = value.trimmed();
    if (text.isEmpty()) {
        return false;
    }

    static const QRegularExpression chineseMinutesAndSeconds(
        QStringLiteral("^\\s*(\\d+)\\s*(?:分钟|分)\\s*(\\d+)\\s*秒\\s*$"));
    const auto chineseMatch = chineseMinutesAndSeconds.match(text);
    if (chineseMatch.hasMatch()) {
        const int seconds = chineseMatch.captured(1).toInt() * 60
                            + chineseMatch.captured(2).toInt();
        if (seconds > 0 && seconds <= 86400) {
            *minimumSeconds = seconds;
            *maximumSeconds = seconds;
            return true;
        }
    }

    static const QRegularExpression range(
        QStringLiteral("^\\s*(\\d+(?:\\.\\d+)?)\\s*(?:-|–|~|至)\\s*"
                       "(\\d+(?:\\.\\d+)?)\\s*(秒|s|分钟|分|min|m)?\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto rangeMatch = range.match(text);
    if (rangeMatch.hasMatch()) {
        const double first = rangeMatch.captured(1).toDouble();
        const double second = rangeMatch.captured(2).toDouble();
        const QString unit = rangeMatch.captured(3).toLower();
        const double multiplier = unit == QStringLiteral("分钟") || unit == QStringLiteral("分")
                                  || unit == QStringLiteral("min") || unit == QStringLiteral("m")
                                      ? 60.0 : 1.0;
        const int a = qRound(first * multiplier);
        const int b = qRound(second * multiplier);
        if (a > 0 && b > 0 && a <= 86400 && b <= 86400) {
            *minimumSeconds = qMin(a, b);
            *maximumSeconds = qMax(a, b);
            return true;
        }
    }

    static const QRegularExpression minuteSecond(
        QStringLiteral("^(\\d{1,3}):(\\d{1,2})$"));
    const auto minuteMatch = minuteSecond.match(text);
    if (minuteMatch.hasMatch()) {
        const int minutePart = minuteMatch.captured(1).toInt();
        const int secondPart = minuteMatch.captured(2).toInt();
        const int seconds = minutePart * 60 + secondPart;
        if (secondPart < 60 && seconds > 0 && seconds <= 86400) {
            *minimumSeconds = seconds;
            *maximumSeconds = seconds;
            return true;
        }
    }

    static const QRegularExpression numberAndUnit(
        QStringLiteral("^\\s*(\\d+(?:\\.\\d+)?)\\s*(秒|s|分钟|分|min|m)?\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = numberAndUnit.match(text);
    if (!match.hasMatch()) {
        return false;
    }
    const QString unit = match.captured(2).toLower();
    const double multiplier = unit == QStringLiteral("分钟") || unit == QStringLiteral("分")
                              || unit == QStringLiteral("min") || unit == QStringLiteral("m")
                                  ? 60.0 : 1.0;
    const int seconds = qRound(match.captured(1).toDouble() * multiplier);
    if (seconds <= 0 || seconds > 86400) {
        return false;
    }
    *minimumSeconds = seconds;
    *maximumSeconds = seconds;
    return true;
}

QString findingId(const QString& code, const QString& scopeId, const QString& fingerprint)
{
    const QByteArray source = (code + QLatin1Char('|') + scopeId + QLatin1Char('|')
                               + fingerprint).toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(source, QCryptographicHash::Sha256)
                                   .toHex());
}

QVariantMap finding(const QString& code,
                    const QString& scopeId,
                    const QString& location,
                    const QString& title,
                    const QString& reason,
                    const QString& suggestion,
                    const QString& fingerprint,
                    const QVariantMap& reviewedStatuses)
{
    const QString id = findingId(code, scopeId, fingerprint);
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("code"), code},
        {QStringLiteral("scopeId"), scopeId},
        {QStringLiteral("location"), location},
        {QStringLiteral("title"), title},
        {QStringLiteral("reason"), reason},
        {QStringLiteral("suggestion"), suggestion},
        {QStringLiteral("status"), reviewedStatuses.value(id).toString()}
    };
}

QString sceneLabel(const EpisodeDraft& episode, const SceneDraft& scene)
{
    const QString title = scene.title.trimmed().isEmpty()
                              ? QStringLiteral("待命名场次") : scene.title.trimmed();
    return episode.title + QStringLiteral(" · 场次 %1：%2")
           .arg(scene.sortOrder + 1).arg(title);
}

QString normalizedText(const QString& text)
{
    QString normalized = text.toLower();
    normalized.remove(QRegularExpression(QStringLiteral("[\\s\\p{P}\\p{S}]")));
    return normalized;
}

} // namespace

QVariantMap QualityAnalyzer::analyze(const ProjectDraft& project,
                                     const QVariantMap& reviewedFindingStatuses)
{
    QVariantList episodes;
    QVariantList findings;
    DurationEstimate projectEstimate;
    QList<SceneEstimate> allSceneEstimates;

    for (const EpisodeDraft& episode : project.episodes) {
        const DurationEstimate episodeEstimate = estimateBlocks(episode.scriptBlocks);
        projectEstimate.seconds += episodeEstimate.seconds;
        const QVariantMap episodeEstimateValue = estimateMap(episodeEstimate,
                                                              episode.brief.targetDuration);

        int targetMinimum = 0;
        int targetMaximum = 0;
        const bool hasEpisodeTarget = parseDuration(episode.brief.targetDuration,
                                                    &targetMinimum, &targetMaximum);
        if (!episode.brief.targetDuration.trimmed().isEmpty() && !hasEpisodeTarget) {
            findings.append(finding(QStringLiteral("invalid_episode_duration_target"), episode.id,
                                    episode.title, QStringLiteral("剧集目标时长格式待确认"),
                                    QStringLiteral("当前目标“%1”无法识别；支持秒、分钟、mm:ss 或数值范围。")
                                        .arg(episode.brief.targetDuration),
                                    QStringLiteral("调整为例如“90 秒”“2 分钟”或“60-90 秒”。"),
                                    episode.brief.targetDuration,
                                    reviewedFindingStatuses));
        }

        QVariantList sceneValues;
        QList<SceneEstimate> sceneEstimates;
        for (const SceneDraft& scene : episode.scenes) {
            const DurationEstimate sceneEstimate = estimateBlocks(episode.scriptBlocks, scene.id);
            SceneEstimate sceneValue{scene.id, sceneLabel(episode, scene), sceneEstimate.seconds};
            sceneEstimates.append(sceneValue);
            allSceneEstimates.append(sceneValue);
            QVariantMap sceneMap = estimateMap(sceneEstimate, {});
            sceneMap.insert(QStringLiteral("id"), scene.id);
            sceneMap.insert(QStringLiteral("title"), sceneValue.title);
            sceneMap.insert(QStringLiteral("targetSeconds"), scene.targetDurationSeconds);
            sceneValues.append(sceneMap);

            QStringList sceneText;
            for (const ScriptBlockDraft& block : episode.scriptBlocks) {
                if (block.sceneId == scene.id) {
                    sceneText.append(block.text);
                }
            }
            const QString sceneFingerprint = scene.title + QLatin1Char('|') + scene.goal
                                             + QLatin1Char('|') + scene.conflictOrTurn
                                             + QLatin1Char('|') + sceneText.join(QLatin1Char('\n'));
            if (scene.goal.trimmed().isEmpty()) {
                findings.append(finding(QStringLiteral("scene_goal_missing"), scene.id,
                                        sceneValue.title, QStringLiteral("场次目标待补充"),
                                        QStringLiteral("当前场次没有记录人物在本场想达成什么。"),
                                        QStringLiteral("补充本场目标；如果暂不确定，可保留空白并跳过。"),
                                        sceneFingerprint, reviewedFindingStatuses));
            }
            if (scene.conflictOrTurn.trimmed().isEmpty()) {
                findings.append(finding(QStringLiteral("scene_conflict_or_turn_missing"), scene.id,
                                        sceneValue.title, QStringLiteral("场次冲突或转折待复核"),
                                        QStringLiteral("当前场次没有记录阻碍、对抗或情势变化。"),
                                        QStringLiteral("核对本场是否需要冲突或转折；没有也可以说明原因。"),
                                        sceneFingerprint, reviewedFindingStatuses));
            }
            if (scene.targetDurationSeconds > 0 && sceneEstimate.seconds > 0.0
                && (sceneEstimate.seconds < scene.targetDurationSeconds * 0.65
                    || sceneEstimate.seconds > scene.targetDurationSeconds * 1.35)) {
                findings.append(finding(
                    QStringLiteral("scene_duration_mismatch"), scene.id, sceneValue.title,
                    QStringLiteral("场次估算时长与目标有差异"),
                    QStringLiteral("文本估算约 %1，目标为 %2 秒；估算仅覆盖文字与粗略动作时间。")
                        .arg(formatDuration(sceneEstimate.seconds))
                        .arg(scene.targetDurationSeconds),
                    QStringLiteral("复核场次目标、文本和后续镜头节奏；检查不会自动删改内容。"),
                    sceneFingerprint + QLatin1Char('|')
                        + QString::number(scene.targetDurationSeconds), reviewedFindingStatuses));
            }
        }

        const double episodeLower = episodeEstimate.seconds * 0.7;
        const double episodeUpper = episodeEstimate.seconds * 1.3;
        if (hasEpisodeTarget && episodeEstimate.seconds > 0.0
            && (episodeUpper < targetMinimum || episodeLower > targetMaximum)) {
            QStringList likelyScenes;
            std::sort(sceneEstimates.begin(), sceneEstimates.end(),
                      [](const SceneEstimate& left, const SceneEstimate& right) {
                          return left.seconds > right.seconds;
                      });
            for (qsizetype index = 0; index < qMin<qsizetype>(3, sceneEstimates.size()); ++index) {
                if (sceneEstimates[index].seconds > 0.0) {
                    likelyScenes.append(sceneEstimates[index].title);
                }
            }
            findings.append(finding(
                QStringLiteral("episode_duration_mismatch"), episode.id, episode.title,
                QStringLiteral("本集目标时长与估算不一致"),
                QStringLiteral("本集估算范围为 %1，目标为 %2；影响时长较大的场次：%3。")
                    .arg(formatDuration(episodeLower) + QStringLiteral("–")
                         + formatDuration(episodeUpper))
                    .arg(episode.brief.targetDuration)
                    .arg(likelyScenes.isEmpty() ? QStringLiteral("暂无已关联场次")
                                                : likelyScenes.join(QStringLiteral("、"))),
                QStringLiteral("先复核场次目标与镜头节奏；本提示不会自动缩减剧本。"),
                QString::number(targetMinimum) + QLatin1Char('|')
                    + QString::number(targetMaximum) + QLatin1Char('|')
                    + QString::number(qRound(episodeEstimate.seconds)), reviewedFindingStatuses));
        }

        QSet<QString> referencedCharacters;
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            if (block.blockType == QStringLiteral("character") && !block.text.trimmed().isEmpty()) {
                referencedCharacters.insert(block.text.trimmed());
            }
        }
        for (const BibleItemDraft& item : project.bibleItems) {
            if (item.itemType != QStringLiteral("character")
                || !referencedCharacters.contains(item.name)) {
                continue;
            }
            const QString goal = item.details.value(QStringLiteral("goal")).toString().trimmed();
            const QString motivation = item.details.value(QStringLiteral("motivation"))
                                           .toString().trimmed();
            if (goal.isEmpty() || motivation.isEmpty()) {
                findings.append(finding(
                    QStringLiteral("character_motivation_unclear"), item.id,
                    episode.title + QStringLiteral(" · ") + item.name,
                    QStringLiteral("角色目标或动机信息不完整"),
                    QStringLiteral("该角色出现在本集剧本中，但创作圣经的目标或动机字段为空。"),
                    QStringLiteral("核对角色行动是否有清楚依据；设定可以暂留待决定。"),
                    episode.id + QLatin1Char('|') + goal + QLatin1Char('|') + motivation,
                    reviewedFindingStatuses));
            }
        }

        QVariantMap episodeValue{
            {QStringLiteral("id"), episode.id},
            {QStringLiteral("title"), episode.title},
            {QStringLiteral("estimate"), episodeEstimateValue},
            {QStringLiteral("scenes"), sceneValues}
        };
        episodes.append(episodeValue);
    }

    if (!project.brief.targetDuration.trimmed().isEmpty()) {
        int minimum = 0;
        int maximum = 0;
        if (!parseDuration(project.brief.targetDuration, &minimum, &maximum)) {
            findings.append(finding(
                QStringLiteral("invalid_project_duration_target"), QStringLiteral("project"),
                QStringLiteral("全剧"), QStringLiteral("全剧目标时长格式待确认"),
                QStringLiteral("当前目标“%1”无法识别；支持秒、分钟、mm:ss 或数值范围。")
                    .arg(project.brief.targetDuration),
                QStringLiteral("调整为例如“90 秒”“2 分钟”或“60-90 秒”。"),
                project.brief.targetDuration, reviewedFindingStatuses));
        } else if (projectEstimate.seconds > 0.0
                   && (projectEstimate.seconds * 1.3 < minimum
                       || projectEstimate.seconds * 0.7 > maximum)) {
            QStringList likelyScenes;
            std::sort(allSceneEstimates.begin(), allSceneEstimates.end(),
                      [](const SceneEstimate& left, const SceneEstimate& right) {
                          return left.seconds > right.seconds;
                      });
            for (qsizetype index = 0; index < qMin<qsizetype>(3, allSceneEstimates.size()); ++index) {
                if (allSceneEstimates[index].seconds > 0.0) {
                    likelyScenes.append(allSceneEstimates[index].title);
                }
            }
            findings.append(finding(
                QStringLiteral("project_duration_mismatch"), QStringLiteral("project"),
                QStringLiteral("全剧"), QStringLiteral("全剧目标时长与估算不一致"),
                QStringLiteral("全剧估算范围为 %1，目标为 %2；影响时长较大的场次：%3。")
                    .arg(formatDuration(projectEstimate.seconds * 0.7) + QStringLiteral("–")
                         + formatDuration(projectEstimate.seconds * 1.3))
                    .arg(project.brief.targetDuration)
                    .arg(likelyScenes.isEmpty() ? QStringLiteral("暂无已关联场次")
                                                : likelyScenes.join(QStringLiteral("、"))),
                QStringLiteral("复核各集目标和重点场次；检查不会自动删改内容。"),
                QString::number(minimum) + QLatin1Char('|') + QString::number(maximum)
                    + QLatin1Char('|') + QString::number(qRound(projectEstimate.seconds)),
                reviewedFindingStatuses));
        }
    }

    for (const EpisodeDraft& episode : project.episodes) {
        QList<SceneEstimate> sceneEstimates;
        for (const SceneDraft& scene : episode.scenes) {
            sceneEstimates.append({scene.id, sceneLabel(episode, scene),
                                   estimateBlocks(episode.scriptBlocks, scene.id).seconds});
        }
        QList<double> nonzeroDurations;
        for (const SceneEstimate& scene : sceneEstimates) {
            if (scene.seconds > 0.0) {
                nonzeroDurations.append(scene.seconds);
            }
        }
        std::sort(nonzeroDurations.begin(), nonzeroDurations.end());
        if (nonzeroDurations.size() >= 3) {
            const double median = nonzeroDurations[nonzeroDurations.size() / 2];
            for (const SceneEstimate& scene : sceneEstimates) {
                if (scene.seconds > median * 2.5) {
                    findings.append(finding(
                        QStringLiteral("scene_pacing_outlier"), scene.id, scene.title,
                        QStringLiteral("场次时长明显高于本集中位数"),
                        QStringLiteral("本场估算 %1，其他有内容场次的中位数约为 %2。")
                            .arg(formatDuration(scene.seconds)).arg(formatDuration(median)),
                        QStringLiteral("核对本场是否需要拆分、压缩或通过镜头节奏处理；此处只提示，不修改剧本。"),
                        QString::number(qRound(scene.seconds)) + QLatin1Char('|')
                            + QString::number(qRound(median)), reviewedFindingStatuses));
                }
            }
        }

        QString currentSpeaker;
        QSet<QString> seenDialogue;
        QHash<QString, QString> firstSpeakerByText;
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            if (block.blockType == QStringLiteral("character")) {
                currentSpeaker = block.text.trimmed();
            } else if (block.blockType == QStringLiteral("dialogue")) {
                const QString normalized = normalizedText(block.text);
                if (normalized.size() >= 8 && !currentSpeaker.isEmpty()) {
                    if (seenDialogue.contains(normalized)
                        && firstSpeakerByText.value(normalized) != currentSpeaker) {
                        findings.append(finding(
                            QStringLiteral("character_voice_duplicate_line"), episode.id,
                            episode.title + QStringLiteral(" · ")
                                + firstSpeakerByText.value(normalized)
                                + QStringLiteral(" / ") + currentSpeaker,
                            QStringLiteral("不同角色出现相同对白"),
                            QStringLiteral("角色“%1”和“%2”有规范化后相同的对白片段。")
                                .arg(firstSpeakerByText.value(normalized), currentSpeaker),
                            QStringLiteral("这可能是有意重复；如非刻意，可核对角色说话方式。"),
                            normalized + QLatin1Char('|') + firstSpeakerByText.value(normalized)
                                + QLatin1Char('|') + currentSpeaker, reviewedFindingStatuses));
                    } else {
                        seenDialogue.insert(normalized);
                        firstSpeakerByText.insert(normalized, currentSpeaker);
                    }
                }
            }
        }
    }

    QSet<QString> repeatedText;
    QSet<QString> reportedRepeatedText;
    QHash<QString, QString> repeatedLocations;
    for (const EpisodeDraft& episode : project.episodes) {
        for (const ScriptBlockDraft& block : episode.scriptBlocks) {
            if (block.blockType != QStringLiteral("dialogue")
                && block.blockType != QStringLiteral("action")) {
                continue;
            }
            const QString normalized = normalizedText(block.text);
            if (normalized.size() < 12) {
                continue;
            }
            if (repeatedText.contains(normalized) && !reportedRepeatedText.contains(normalized)) {
                const QString repeatedLocation = block.sceneId.isEmpty()
                    ? episode.title + QStringLiteral(" · 段落 %1").arg(block.sortOrder + 1)
                    : [&episode, &block]() {
                          const auto scene = std::find_if(
                              episode.scenes.cbegin(), episode.scenes.cend(),
                              [&block](const SceneDraft& candidate) {
                                  return candidate.id == block.sceneId;
                              });
                          return scene == episode.scenes.cend()
                              ? episode.title + QStringLiteral(" · 段落 %1")
                                    .arg(block.sortOrder + 1)
                              : sceneLabel(episode, *scene);
                      }();
                findings.append(finding(
                    QStringLiteral("repeated_script_information"), episode.id,
                    repeatedLocations.value(normalized) + QStringLiteral(" / ")
                        + repeatedLocation,
                    QStringLiteral("剧本中出现重复内容"),
                    QStringLiteral("有多段对白或动作在去除空格和标点后完全相同。"),
                    QStringLiteral("可能是刻意重复；请检查是否重复表达了同一信息。"),
                    normalized, reviewedFindingStatuses));
                reportedRepeatedText.insert(normalized);
            } else {
                repeatedText.insert(normalized);
                const QString location = block.sceneId.isEmpty()
                    ? episode.title + QStringLiteral(" · 段落 %1").arg(block.sortOrder + 1)
                    : [&episode, &block]() {
                          const auto scene = std::find_if(
                              episode.scenes.cbegin(), episode.scenes.cend(),
                              [&block](const SceneDraft& candidate) {
                                  return candidate.id == block.sceneId;
                              });
                          return scene == episode.scenes.cend()
                              ? episode.title + QStringLiteral(" · 段落 %1")
                                    .arg(block.sortOrder + 1)
                              : sceneLabel(episode, *scene);
                      }();
                repeatedLocations.insert(normalized, location);
            }
        }
    }

    for (const BibleItemDraft& item : project.bibleItems) {
        if (item.certaintyStatus != QStringLiteral("undecided")) {
            continue;
        }
        findings.append(finding(
            QStringLiteral("unresolved_bible_item"), item.id, item.name,
            QStringLiteral("有待决定的创作设定"),
            QStringLiteral("此设定仍标记为“待决定”，可能影响依赖它的剧情内容。"),
            QStringLiteral("确定设定前，可先检查相关剧本和引用范围。"),
            item.name + QLatin1Char('|') + item.description, reviewedFindingStatuses));
    }

    QVariantList sortedFindings = findings;
    std::sort(sortedFindings.begin(), sortedFindings.end(), [](const QVariant& left,
                                                               const QVariant& right) {
        const QVariantMap leftMap = left.toMap();
        const QVariantMap rightMap = right.toMap();
        if (leftMap.value(QStringLiteral("status")).toString().isEmpty()
            != rightMap.value(QStringLiteral("status")).toString().isEmpty()) {
            return leftMap.value(QStringLiteral("status")).toString().isEmpty();
        }
        return leftMap.value(QStringLiteral("location")).toString()
               < rightMap.value(QStringLiteral("location")).toString();
    });

    return {
        {QStringLiteral("projectEstimate"), estimateMap(projectEstimate,
                                                         project.brief.targetDuration)},
        {QStringLiteral("episodes"), episodes},
        {QStringLiteral("findings"), sortedFindings},
        {QStringLiteral("findingCount"), findings.size()},
        {QStringLiteral("openFindingCount"), std::count_if(
             findings.cbegin(), findings.cend(), [](const QVariant& value) {
                 return value.toMap().value(QStringLiteral("status")).toString().isEmpty();
             })}
    };
}

} // namespace sceneforge::project
