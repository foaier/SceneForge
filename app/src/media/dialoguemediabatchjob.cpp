#include "dialoguemediabatchjob.h"
#include "waveassetio.h"
#include "audiosignalcheckjob.h"
#include <QJsonObject>

namespace sceneforge::media {
namespace {
QVariantMap checkEntry(const DialogueMediaBatchEntry& entry, const std::atomic_bool& cancelled)
{
    auto row = entry.row;
    if (entry.signalOnly) {
        const auto result = checkAudioSignal(entry.input.root, entry.input.audioAsset, entry.input.audio, cancelled);
        if (!result.success) {
            row.insert("state", cancelled.load() ? "cancelled" : "failed");
            row.insert("message", cancelled.load() ? QStringLiteral("本句信号检查已取消，没有完整结果。") : result.error);
            return row;
        }
        auto findings = result.report.value("findings").toList();
        if (row.value("staleAudio").toBool()) findings.append(QVariantMap{{"rule", "stale_audio"}, {"message", QStringLiteral("录音对应的台词或声音要求可能过期，请对照试听。")}});
        row.insert("signalReport", result.report); row.insert("findings", findings);
        row.insert("state", "checked"); row.insert("sourcesVerified", false);
        row.insert("message", QStringLiteral("已测量本句源片段，等待批次结束的原件复核。"));
        return row;
    }
    auto result = checkDialogueMedia(entry.input, cancelled);
    if (!result.success) {
        row.insert("state", cancelled.load() ? "cancelled" : "failed");
        row.insert("message", cancelled.load() ? QStringLiteral("本句读取已取消，没有完整结果。") : result.error);
        return row;
    }
    QVariantMap comparison;
    if (!entry.formalSubtitle.isEmpty())
        comparison = compareSubtitleTiming(result.report, entry.formalSubtitle.value("cue").toMap(), entry.formalSubtitle.value("peers").toList());
    if (!entry.input.subtitle.id.isEmpty()) {
        comparison = compareDialogueSubtitle(result.report, entry.cue.value("index").toInt());
        auto actual = comparison.value("cue").toMap(); actual.remove("label");
        if (actual.isEmpty() || QJsonObject::fromVariantMap(actual) != QJsonObject::fromVariantMap(entry.cue)) {
            row.insert("state", "failed"); row.insert("message", QStringLiteral("字幕段与已确认快照不同，请重新明确选择；未按序号自动匹配。")); return row;
        }
    }
    auto findings = result.report.value("findings").toList();
    findings.append(comparison.value("findings").toList());
    if (entry.input.subtitle.id.isEmpty() && entry.formalSubtitle.isEmpty()) findings.append(QVariantMap{{"rule", "subtitle_unlinked"}, {"message", QStringLiteral("本句未关联字幕，字幕内容与时间未检查。")}});
    if (!entry.formalSubtitle.isEmpty()) {
        auto selected = entry.formalSubtitle; selected.remove("peers");
        result.report.insert("formalSubtitle", selected);
        const auto cue = selected.value("cue").toMap();
        if (cue.value("status") != "reviewed") findings.append(QVariantMap{{"rule", "subtitle_review"}, {"message", cue.value("message")}});
    }
    if (row.value("staleAudio").toBool()) findings.append(QVariantMap{{"rule", "stale_audio"}, {"message", QStringLiteral("台词、来源或声音要求与录音快照不同，需另行对照试听。")}});
    // 整集仅保留明确关联的字幕段，避免为每句重复保留整份字幕文件。
    result.report.remove("cues");
    row.insert("report", result.report); row.insert("comparison", comparison); row.insert("findings", findings);
    row.insert("state", "checked"); row.insert("sourcesVerified", false);
    row.insert("message", QStringLiteral("已读取本句实际时间，等待批次结束的原件复核。"));
    return row;
}
struct Source {
    QString root, path, sha256;
    qint64 size = 0;
    QList<int> rows;
};
void verifySources(const QList<DialogueMediaBatchEntry>& entries, DialogueMediaBatchResult* result,
    const std::atomic_bool& cancelled, const DialogueMediaBatchProgress& progress)
{
    QMap<QString, Source> sources;
    const auto add = [&](const QString& root, const QString& path, const QString& digest, qint64 size, int row) {
        // 相同文件的不同登记身份也须分别校验，不能按路径跳过冲突快照。
        const auto key = root + QChar(0) + path + QChar(0) + digest + QChar(0) + QString::number(size);
        auto& source = sources[key]; source.root = root; source.path = path; source.sha256 = digest; source.size = size; source.rows.append(row);
    };
    for (qsizetype i = 0; i < entries.size(); ++i) {
        if (result->rows[i].toMap().value("state") != "checked") continue;
        const auto& input = entries[i].input;
        add(input.root, input.audioAsset.value("relativePath").toString(), input.audioAsset.value("sha256").toString(), input.audioAsset.value("fileSize").toLongLong(), int(i));
        for (const auto& asset : {input.video, input.subtitle}) if (!asset.id.isEmpty()) add(input.root, asset.relativePath, asset.sha256, asset.fileSize, int(i));
    }
    for (const auto& source : sources) {
        if (cancelled.load()) return;
        progress(-1, {});
        QString error;
        const auto path = safeWaveAssetFile(source.root, source.path);
        const bool valid = !path.isEmpty() && verifyWaveAssetDigest(path, source.sha256, source.size, cancelled, &error);
        if (cancelled.load()) return;
        if (!valid) for (const auto i : source.rows) {
            auto row = result->rows[i].toMap(); row.remove("report"); row.remove("signalReport"); row.remove("comparison"); row.remove("findings");
            row.insert("state", "source_changed"); row.insert("sourcesVerified", false);
            row.insert("message", QStringLiteral("结束复核发现媒体原件缺失、变化或不可读取，已撤回本句结果。请核对文件并重新检查。"));
            result->rows[i] = row; progress(i, row);
        }
    }
    if (cancelled.load()) return;
    result->finalVerificationComplete = true;
    for (qsizetype i = 0; i < result->rows.size(); ++i) {
        auto row = result->rows[i].toMap();
        if (row.value("state") != "checked") continue;
        row.insert("sourcesVerified", true);
        row.insert("message", entries[i].signalOnly ? QStringLiteral("源片段测量和结束原件复核完成；不代表对白清晰度、混音或音画同步通过。")
            : QStringLiteral("实际时间读取和结束原件复核完成；仅为本次检查快照，不代表口型或听感通过。"));
        result->rows[i] = row;
    }
}
}
DialogueMediaBatchResult checkDialogueMediaBatch(const QList<DialogueMediaBatchEntry>& entries,
    const std::atomic_bool& cancelled, const DialogueMediaBatchProgress& progress)
{
    DialogueMediaBatchResult result;
    for (const auto& entry : entries) result.rows.append(entry.row);
    for (qsizetype i = 0; i < entries.size(); ++i) {
        if (!entries[i].ready) continue;
        if (cancelled.load()) break;
        auto row = entries[i].row; row.insert("state", "checking"); progress(int(i), row);
        try { row = checkEntry(entries[i], cancelled); }
        catch (...) { row.insert("state", "failed"); row.insert("message", QStringLiteral("本句读取异常中止，未采用不完整结果。")); }
        result.rows[i] = row; progress(int(i), row);
    }
    // 取消保留已完成的历史读取，明确剩余内容没有检查，也没有结束复核。
    for (qsizetype i = 0; i < entries.size(); ++i) {
        auto row = result.rows[i].toMap();
        if (row.value("state") == "pending") {
            row.insert("state", "not_checked"); row.insert("message", QStringLiteral("批次已取消，本句尚未读取。")); result.rows[i] = row;
        }
    }
    if (!cancelled.load()) verifySources(entries, &result, cancelled, progress);
    return result;
}
} // 命名空间 sceneforge::media
