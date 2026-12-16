#include "projectcontroller.h"
#include "sequenceinputs.h"
#include "editsequencecodec.h"
#include "trustcatalog.h"
#include "trustlabelrules.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
QString digest(const QVariantMap& value)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
}
QVariantMap inspectDelivery(const ProjectInfo& info, const ProjectDraft& draft, const EditSequenceDraft& sequence,
    const QVariantMap& target, const QVariantMap& playback)
{
    const media::FrameTime clock(sequence.frameRate);
    QVariantList findings, sources, subtitles, files;
    QHash<QString, qint64> positions;
    qint64 endFrame = 1;
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) {
        positions.insert(clip.id, clip.startFrame);
        positions.insert(clip.source.assetId, clip.startFrame);
        endFrame = std::max(endFrame, clip.startFrame + sequenceVideoFrameCount(clip, sequence.frameRate));
    }
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) {
        positions.insert(clip.id, clock.frameAtSample(clip.startSample, sequence.sampleRate));
        positions.insert(clip.source.assetId, positions.value(clip.id));
        endFrame = std::max(endFrame, qint64(clock.frameAtSample(clip.startSample + sequenceAudioSampleCount(clip), sequence.sampleRate)));
    }
    for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips)
        endFrame = std::max(endFrame, qint64(media::frameAtBoundary(clip.end, sequence.frameRate)));
    for (const auto& binding : sequence.subtitleBindings)
        endFrame = std::max(endFrame, qint64(clock.frameAtSample(binding.startSample
            + (binding.sourceOutMilliseconds - binding.sourceInMilliseconds) * 48 - 1, sequence.sampleRate)) + 1);
    const auto add = [&](const QString& code, const QString& message, const QString& objectId = QString(),
                         qint64 frame = 0, bool canIgnore = true, bool blocking = false) {
        QVariantMap finding{{"code", code}, {"message", message}, {"objectId", objectId},
            {"firstFrame", frame}, {"endFrame", frame + 1}, {"canIgnore", canIgnore}, {"blocking", blocking},
            {"status", "open"}, {"reason", QString{}}};
        finding.insert("id", digest(finding)); findings.append(finding);
    };
    SequenceInputPlan inputs; QString inputError;
    const bool inputsReady = collectSequenceInputs(draft, sequence.versionId, &inputs, &inputError);
    if (!inputsReady) add("media_inputs", inputError, sequence.versionId, 0, false, true);
    else for (const auto& issue : inputs.issues) add(issue.code, issue.message, issue.clipId, positions.value(issue.clipId));
    for (const auto& asset : draft.mediaAssets) {
        if (!positions.contains(asset.id)) continue;
        const QFileInfo file(QDir(info.path).filePath(asset.relativePath));
        sources.append(QVariantMap{{"id", asset.id}, {"sha256", asset.sha256}, {"sourceType", asset.sourceType},
            {"sourceName", asset.sourceName}, {"rightsStatus", asset.rightsStatus}, {"path", asset.relativePath}});
        files.append(QVariantMap{{"id", asset.id}, {"size", file.size()}, {"modified", file.lastModified().toMSecsSinceEpoch()}, {"exists", file.isFile()}});
        if (!file.isFile() || file.size() != asset.fileSize)
            add("missing_media", QStringLiteral("素材缺失或文件大小已改变：") + asset.sourceName, asset.id, positions.value(asset.id), false, true);
        if (asset.rightsStatus != "authorized") add("rights", QStringLiteral("使用授权待确认：") + asset.sourceName, asset.id, positions.value(asset.id));
    }
    for (const auto& image : inputs.images) {
        sources.append(image);
        const QFileInfo file(QDir(info.path).filePath(image.value("path").toString()));
        files.append(QVariantMap{{"id", image.value("id")}, {"size", file.size()}, {"modified", file.lastModified().toMSecsSinceEpoch()}});
    }
    int bindingIndex = 0;
    for (const auto& binding : sequence.subtitleBindings) {
        const auto style = binding.style.value_or(defaultSequenceSubtitleStyle(bindingIndex++));
        if (!binding.visible || !style.enabled) continue;
        const qint64 first = clock.frameAtSample(binding.startSample, sequence.sampleRate);
        const auto track = std::find_if(draft.subtitleTracks.cbegin(), draft.subtitleTracks.cend(), [&](const auto& item) { return item.id == binding.trackId; });
        if (track == draft.subtitleTracks.cend()) { add("subtitle_missing", QStringLiteral("关联字幕轨已缺失。"), binding.id, first); continue; }
        subtitles.append(subtitleTrackMap(*track));
        if (!binding.origin && track->language.compare(sequence.language, Qt::CaseInsensitive) != 0)
            add("subtitle_language", QStringLiteral("字幕语言与交付版本不同，请确认语言范围。"), binding.id, first);
        if (style.x < .05 || style.y < .05 || style.x + style.width > .95 || style.y + style.height > .95)
            add("subtitle_safe_area", QStringLiteral("字幕框接近画面边界；5% 留边为产品建议，平台安全区仍须核实。"), binding.id, first);
        add("subtitle_occlusion", QStringLiteral("请播放检查字幕是否挡住人物、图卡或重要画面；当前没有自动确认人脸遮挡。"), binding.id, first);
        for (const auto& segment : track->segments) {
            if (segment.endMilliseconds <= binding.sourceInMilliseconds || segment.startMilliseconds >= binding.sourceOutMilliseconds) continue;
            const auto frame = clock.frameAtSample(binding.startSample
                + std::max(qint64(0), segment.startMilliseconds - binding.sourceInMilliseconds) * 48, sequence.sampleRate);
            const auto view = subtitleSegmentView(draft, *track, segment);
            if (view.value("status") == "needs_review") add("subtitle_relation", view.value("message").toString(), binding.id, frame);
            if (!view.value("differences").toString().isEmpty()) add("subtitle_readability", view.value("differences").toString(), binding.id, frame);
        }
    }
    for (const auto& value : playback.value("findings").toList()) {
        const auto item = value.toMap();
        add("playback_" + item.value("category").toString(), item.value("message").toString(),
            item.value("clipId").toString(), item.value("firstFrame").toLongLong());
    }
    add("visual_review", QStringLiteral("请播放完整版本，检查主体裁切、片头片尾、画面文字与字幕布局。"), sequence.versionId);
    auto ranges = playback.value("runs").toList();
    std::sort(ranges.begin(), ranges.end(), [](const auto& a, const auto& b) { return a.toMap().value("firstFrame").toLongLong() < b.toMap().value("firstFrame").toLongLong(); });
    qint64 covered = 0;
    for (const auto& range : ranges) if (range.toMap().value("firstFrame").toLongLong() <= covered)
        covered = std::max(covered, range.toMap().value("endFrame").toLongLong());
    if (covered < endFrame) add("playback_incomplete", QStringLiteral("当前修订的音画检查尚未覆盖完整版本；未检查范围不能视为无黑帧、空白或声音问题。"), sequence.versionId, covered);
    const auto preset = target.value("preset").toMap();
    const auto output = target.value("output").toMap();
    const int width = output.value("width", sequence.width).toInt(), height = output.value("height", sequence.height).toInt();
    if (!preset.isEmpty()) {
        if (preset.value("width").toInt() != width || preset.value("height").toInt() != height)
            add("platform_dimensions", QStringLiteral("输出 %1×%2 与所选预设 %3×%4 不同。").arg(width).arg(height).arg(preset.value("width").toInt()).arg(preset.value("height").toInt()), sequence.versionId);
        if (output.value("rateNumerator", sequence.frameRate.numerator).toLongLong() * preset.value("rateDenominator").toLongLong()
            != preset.value("rateNumerator").toLongLong() * output.value("rateDenominator", sequence.frameRate.denominator).toLongLong())
            add("platform_rate", QStringLiteral("输出帧率与所选预设不同，请复核丢帧、重复帧及兼容性。"), sequence.versionId);
        for (const auto& fieldValue : preset.value("fields").toList()) {
            const auto field = fieldValue.toMap();
            const bool expired = !field.value("reviewAfter").toString().isEmpty()
                && QDate::fromString(field.value("reviewAfter").toString(), Qt::ISODate) < QDate::currentDate();
            if (field.value("category") != "user_custom") add("platform_" + field.value("key").toString(),
                QStringLiteral("%1：%2；%3；来源：%4。尚未证明满足当前平台要求。").arg(field.value("field").toString(),
                    field.value("value").toString(), expired ? QStringLiteral("已过期") : field.value("status").toString(), field.value("source").toString()), sequence.versionId);
        }
    }
    QByteArray encoded; encodeEditSequence(sequence, &encoded, nullptr);
    QVariantMap basis{{"projectId", info.id}, {"ruleReviewDate", QDate::currentDate().toString(Qt::ISODate)},
        {"sequence", QJsonDocument::fromJson(encoded).object().toVariantMap()},
        {"target", target}, {"sources", sources}, {"subtitles", subtitles}, {"files", files},
        {"inputDigest", QString::fromLatin1(inputs.contextDigest.toHex())}, {"playback", playback}};
    return {{"ready", true}, {"versionId", sequence.versionId}, {"revisionId", sequence.revisionId},
        {"checkedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}, {"basis", basis},
        {"basisDigest", digest(basis)}, {"findings", findings}, {"fileLabelStatus", "undetermined"},
        {"blocked", std::any_of(findings.cbegin(), findings.cend(), [](const auto& f) { return f.toMap().value("blocking").toBool(); })}};
}
}

QVariantMap ProjectController::deliveryReviewWorkspace(const QVariantMap& baseline, const QVariantMap& target) const
{
    ProjectInfo info; ProjectDraft draft; QString error;
    if (!captureEditSequence(baseline, &info, &draft, &error)) return {{"ready", false}, {"error", error}};
    if (QJsonDocument::fromVariant(target).toJson().size() > 128 * 1024) return {{"ready", false}, {"error", QStringLiteral("交付目标记录过大。")}};
    const auto version = baseline.value("sequence").toMap().value("versionId").toString();
    const auto sequence = std::find_if(draft.editSequences.cbegin(), draft.editSequences.cend(), [&](const auto& s) { return s.versionId == version; });
    if (sequence == draft.editSequences.cend()) return {{"ready", false}, {"error", QStringLiteral("交付版本不存在。")}};
    const auto playback = m_repository.loadSequenceReviewWorkspace(version, sequence->revisionId, &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    auto current = inspectDelivery(info, draft, *sequence, target, playback);
    const auto rights = m_repository.trustRecords("trust_rights", &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto catalog = m_repository.trustCatalog(draft, &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto assessment = assessTrustAsset("sequence:" + version, catalog, rights);
    auto findings = current.value("findings").toList();
    // 旧素材状态仅作历史资料；当前交付使用完整权利记录及全部已知引用。
    findings.removeIf([](const auto& value) { return value.toMap().value("code") == "rights"; });
    const QHash<QString, QString> statusNames{{"pending", QStringLiteral("待确认")}, {"restricted", QStringLiteral("有限制")},
        {"expired", QStringLiteral("已过期")}, {"unusable", QStringLiteral("不可使用")}, {"confirmed", QStringLiteral("用户已确认")}};
    for (const auto& value : assessment.value("rightsWarnings").toList()) {
        const auto warning = value.toMap(); const auto key = warning.value("key").toString();
        const auto asset = catalog.value(key).toMap();
        qint64 firstFrame = 0;
        for (const auto& location : asset.value("locations").toList()) if (location.toMap().value("key") == "sequence:" + version)
            firstFrame = location.toMap().value("firstFrame").toLongLong();
        const auto declaration = warning.value("userDeclaration").toMap();
        QVariantMap finding{{"code", "trust_rights"}, {"key", key}, {"objectId", asset.value("objectId")},
            {"message", QStringLiteral("%1：%2。%3 %4 商业用途：%5（用户声明）；请复核全部已知引用。")
                .arg(warning.value("title").toString(), statusNames.value(warning.value("status").toString(), warning.value("status").toString()),
                    declaration.value("restrictions").toString(), warning.value("message").toString(), declaration.value("commercialUse", "unknown").toString())},
            {"firstFrame", firstFrame}, {"endFrame", firstFrame + 1}, {"canIgnore", true}, {"blocking", false},
            {"status", "open"}, {"reason", ""}, {"classification", "recorded_fact"}, {"evidence", warning},
            {"affectedLocations", assessTrustAsset(key, catalog, rights).value("affectedLocations")}};
        finding.insert("id", digest(finding)); findings.append(finding);
    }
    const auto risk = trustRiskWorkspace();
    if (!risk.value("ready").toBool()) return {{"ready", false}, {"error", risk.value("error")}};
    current.insert("rightsSummary", assessment);
    current.insert("riskReview", risk);
    const auto credentials = m_repository.trustRecords("trust_credential", &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto labels = assessTrustLabels(target, assessment, credentials);
    current.insert("labels", labels);
    QVariantMap labelFinding{{"code", "file_label_unknown"}, {"message", labels.value("message")}, {"objectId", version},
        {"firstFrame", 0}, {"endFrame", 1}, {"canIgnore", false}, {"blocking", labels.value("blocked")},
        {"status", "open"}, {"reason", ""}, {"classification", "uncertain"}, {"evidence", labels.value("rules")}};
    labelFinding.insert("id", digest(labelFinding)); findings.append(labelFinding);
    if (labels.value("blocked").toBool()) current.insert("blocked", true);
    current.insert("findings", findings);
    auto basis = current.value("basis").toMap();
    basis.insert("rightsAssessment", assessment); basis.insert("riskBasis", risk.value("basisDigest"));
    basis.insert("riskRecordId", risk.value("recordId"));
    basis.insert("labels", labels);
    current.insert("basis", basis); current.insert("basisDigest", digest(basis));
    auto history = m_repository.deliveryReviewHistory(&error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    QVariantMap latest;
    // 只允许最近一次检查作为当前结论；改目标再改回也不能使被替代的检查自动有效。
    for (auto& value : history) {
        auto entry = value.toMap();
        const bool valid = latest.isEmpty() && entry.value("basisDigest") == current.value("basisDigest");
        entry.insert("current", valid); entry.insert("state", valid ? "current" : "needs_review");
        if (latest.isEmpty()) latest = entry;
        value = entry;
    }
    if (latest.value("current").toBool()) {
        current.insert("recordId", latest.value("recordId")); current.insert("findings", latest.value("findings"));
        current.insert("checkedAt", latest.value("checkedAt"));
    }
    current.insert("current", latest.value("current").toBool()); current.insert("history", history);
    return current;
}

QVariantMap ProjectController::deliveryPreferences() const
{
    QString error;
    auto result = m_repository.deliveryPreferences(&error);
    if (!error.isEmpty()) result.insert("error", error);
    return result;
}

bool ProjectController::saveDeliveryPreferences(const QVariantMap& preferences)
{
    if (!ensureNoPackageTask()) return false;
    QString error;
    if (!m_repository.saveDeliveryPreferences(preferences, &error)) { setError(error); return false; }
    clearError(); return true;
}

QVariantMap ProjectController::runDeliveryReview(const QVariantMap& baseline, const QVariantMap& target)
{
    if (!ensureNoPackageTask()) return {{"ready", false}, {"error", errorMessage()}};
    auto report = deliveryReviewWorkspace(baseline, target);
    if (!report.value("ready").toBool()) { setError(report.value("error").toString()); return report; }
    report.remove("history"); report.remove("recordId"); report.remove("current");
    report.insert("checkedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    QString error;
    if (!m_repository.appendDeliveryReview(report, &error)) { setError(error); return {{"ready", false}, {"error", error}}; }
    clearError(); return deliveryReviewWorkspace(baseline, target);
}

bool ProjectController::reviewDeliveryFinding(const QVariantMap& baseline, const QVariantMap& target,
    const QString& recordId, const QString& findingId, const QString& status, const QString& reason)
{
    if (!ensureNoPackageTask()) return false;
    auto report = deliveryReviewWorkspace(baseline, target);
    if (!report.value("current").toBool() || report.value("recordId").toString() != recordId
        || (status != "ignored" && status != "addressed" && status != "open")
        || (status != "open" && reason.trimmed().isEmpty()) || reason.size() > 2000) {
        setError(QStringLiteral("检查依据已变化或缺少处理理由，请重新检查。")); return false;
    }
    auto findings = report.value("findings").toList(); bool found = false;
    for (auto& value : findings) {
        auto finding = value.toMap();
        if (finding.value("id").toString() != findingId) continue;
        if (!finding.value("canIgnore").toBool()) { setError(QStringLiteral("必需标识、无法判定项或硬错误不能通过普通问题处理解除。")); return false; }
        finding.insert("status", status); finding.insert("reason", reason.trimmed());
        finding.insert("reviewedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)); value = finding; found = true;
    }
    if (!found) { setError(QStringLiteral("该问题不属于当前检查。")); return false; }
    report.remove("history"); report.remove("recordId"); report.remove("current");
    report.insert("previousRecordId", recordId); report.insert("findings", findings);
    QString error;
    if (!m_repository.appendDeliveryReview(report, &error)) { setError(error); return false; }
    clearError(); return true;
}
} // namespace sceneforge::project
