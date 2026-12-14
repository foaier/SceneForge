#include "sequenceframeanalysis.h"
#include <QCryptographicHash>
#include <QHash>
#include <QJsonObject>
#include <QRectF>
#include <QSet>
#include <QtGui/qrgba64.h>
#include "../project/sequencesync.h"
#include "../project/sequencesyncpoint.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace sceneforge::media {
namespace {
constexpr qint64 maximumAnalysisPixels = 180'000'000;
constexpr qsizetype maximumFindings = 100;
constexpr qint64 maximumLayoutComparisons = 250'000;
constexpr int motionThumbnailWidth = 48;
constexpr int motionThumbnailHeight = 27;
struct MotionVector { qint64 frame = 0; int x = 0, y = 0; };
QByteArray motionThumbnail(const QRgba64* pixels, QSize size)
{
    QByteArray result(motionThumbnailWidth * motionThumbnailHeight, Qt::Uninitialized);
    for (int y = 0; y < motionThumbnailHeight; ++y) {
        const int sourceY = std::min(size.height() - 1, (y * size.height() + size.height() / 2) / motionThumbnailHeight);
        for (int x = 0; x < motionThumbnailWidth; ++x) {
            const int sourceX = std::min(size.width() - 1, (x * size.width() + size.width() / 2) / motionThumbnailWidth);
            const auto value = pixels[qint64(sourceY) * size.width() + sourceX];
            const double luma = .2126 * value.red() + .7152 * value.green() + .0722 * value.blue();
            result[y * motionThumbnailWidth + x] = char(std::clamp(int(std::lround(luma / 257.0)), 0, 255));
        }
    }
    return result;
}
bool estimateGlobalTranslation(const QByteArray& previous, const QByteArray& current, int* dx, int* dy)
{
    const auto variance = [](const QByteArray& image) {
        qint64 sum = 0, squares = 0;
        for (const auto value : image) { const int pixel = uchar(value); sum += pixel; squares += pixel * pixel; }
        const double mean = double(sum) / image.size();
        return double(squares) / image.size() - mean * mean;
    };
    if (previous.size() != motionThumbnailWidth * motionThumbnailHeight || current.size() != previous.size()
        || variance(previous) < 64 || variance(current) < 64) return false;
    constexpr int searchRadius = 2, border = searchRadius;
    double best = std::numeric_limits<double>::max(), second = best;
    int bestX = 0, bestY = 0;
    for (int offsetY = -searchRadius; offsetY <= searchRadius; ++offsetY)
        for (int offsetX = -searchRadius; offsetX <= searchRadius; ++offsetX) {
            qint64 difference = 0; int samples = 0;
            for (int y = border; y < motionThumbnailHeight - border; ++y)
                for (int x = border; x < motionThumbnailWidth - border; ++x) {
                    const int left = uchar(previous[(y + offsetY) * motionThumbnailWidth + x + offsetX]);
                    const int right = uchar(current[y * motionThumbnailWidth + x]);
                    difference += std::abs(left - right); ++samples;
                }
            const double score = double(difference) / samples;
            if (score < best) { second = best; best = score; bestX = offsetX; bestY = offsetY; }
            else if (score < second) second = score;
        }
    if (best > 18 || std::hypot(bestX, bestY) < .75 || second - best < std::max(2.0, best * .15)) return false;
    *dx = bestX; *dy = bestY; return true;
}
double laplacianVariance(const QRgba64* pixels, QSize size)
{
    if (!pixels || size.width() < 3 || size.height() < 3) return 0.0;
    double sum = 0.0, squares = 0.0; qint64 count = 0;
    const auto luma = [&](int x, int y) {
        const auto value = pixels[qint64(y) * size.width() + x];
        return (.2126 * value.red() + .7152 * value.green() + .0722 * value.blue()) / 257.0;
    };
    const int stepX = std::max(1, size.width() / 320), stepY = std::max(1, size.height() / 180);
    for (int y = 1; y + 1 < size.height(); y += stepY) for (int x = 1; x + 1 < size.width(); x += stepX) {
        const auto value = luma(x - 1, y) + luma(x + 1, y) + luma(x, y - 1) + luma(x, y + 1) - 4.0 * luma(x, y);
        sum += value; squares += value * value; ++count;
    }
    if (count <= 1) return 0.0;
    const double mean = sum / count;
    return std::max(0.0, squares / count - mean * mean);
}
}
SequenceFrameAnalysisResult analyzeSequencePreviewFrames(qint64 firstFrame, qint64 endFrame, QSize size,
    const std::function<bool(qint64, QByteArray*, QString*)>& readRgba64, const std::atomic_bool& cancelled)
{
    SequenceFrameAnalysisResult result;
    const auto fail = [&](const QString& message) {
        result.error = message; result.report.clear(); return result;
    };
    if (!readRgba64 || firstFrame < 0 || endFrame <= firstFrame || size.width() <= 0 || size.height() <= 0)
        return fail(QStringLiteral("画面检查区间、规格或读取接口无效。"));
    const qint64 pixels = qint64(size.width()) * size.height();
    if (endFrame - firstFrame > maximumAnalysisPixels / pixels) {
        result.report = {{"state", "skipped"}, {"analyzedFrames", 0}, {"pixelBudget", maximumAnalysisPixels},
            {"message", QStringLiteral("所选范围超过自动画面检查预算；请缩小时间区间后重试。")}};
        result.success = true; return result;
    }
    QVariantList findings;
    qint64 blackStart = -1, duplicateStart = -1, duplicateEnd = -1;
    QByteArray previousDigest; bool previousBlack = false, truncated = false;
    QByteArray previousMotionThumbnail;
    QList<MotionVector> motionWindow;
    bool jitterRunActive = false; qint64 jitterFirstFrame = -1, jitterEndFrame = -1;
    qint64 motionBlurStart = -1, motionBlurEnd = -1;
    const auto append = [&](const QString& rule, qint64 first, qint64 end, const QString& message) {
        if (findings.size() >= maximumFindings) { truncated = true; return; }
        findings.append(QVariantMap{{"rule", rule}, {"firstFrame", first}, {"endFrame", end},
            {"sequenceFrame", first}, {"message", message}, {"requiresHumanReview", true}});
    };
    const auto flushBlack = [&](qint64 end) {
        if (blackStart < 0) return;
        append("near_black", blackStart, end, QStringLiteral("缩放预览画面几乎全黑，可能是黑帧、转场或有意淡出；请查看原画面并核对时间线。"));
        blackStart = -1;
    };
    const auto flushDuplicate = [&] {
        if (duplicateStart < 0) return;
        append("repeated_preview_frame", duplicateStart, duplicateEnd,
            QStringLiteral("连续缩放预览画面相同，可能是定格、帧率转换保持帧或重复画面；请试听／观看核对。"));
        duplicateStart = duplicateEnd = -1;
    };
    const auto flushJitter = [&] {
        if (!jitterRunActive) return;
        append("camera_jitter_risk", jitterFirstFrame, jitterEndFrame,
            QStringLiteral("缩小预览帧在短时间内出现多次反向全局位移，可能是相机抖动，也可能是有意手持运动；请观看原片复核。"));
        jitterRunActive = false; jitterFirstFrame = jitterEndFrame = -1;
    };
    const auto flushMotionBlur = [&](qint64 end) {
        if (motionBlurStart < 0) return;
        append("motion_blur_risk", motionBlurStart, end,
            QStringLiteral("当前缩放预览帧的局部锐度低于自动检查阈值，且存在相邻帧运动；可能是运动模糊、失焦或缩放损失，请查看原画面复核。"));
        motionBlurStart = motionBlurEnd = -1;
    };
    for (qint64 frame = firstFrame; frame < endFrame; ++frame) {
        if (cancelled.load()) return fail(QStringLiteral("画面检查已取消，未保留部分报告。"));
        QByteArray rgba64; QString error;
        if (!readRgba64(frame, &rgba64, &error))
            return fail(error.isEmpty() ? QStringLiteral("无法读取缩放预览画面，未保留部分报告。") : error);
        if (rgba64.size() != pixels * 8)
            return fail(QStringLiteral("预览画面长度与登记尺寸不符，未保留部分报告。"));
        const auto* values = reinterpret_cast<const QRgba64*>(rgba64.constData());
        const auto thumbnail = motionThumbnail(values, size);
        int dx = 0, dy = 0;
        const bool hasTranslation = !previousMotionThumbnail.isEmpty()
            && estimateGlobalTranslation(previousMotionThumbnail, thumbnail, &dx, &dy);
        if (hasTranslation) {
            motionWindow.append({frame, dx, dy});
            while (motionWindow.size() > 8) motionWindow.removeFirst();
            int reversals = 0; double totalMotion = 0;
            for (qsizetype index = 0; index < motionWindow.size(); ++index) {
                const auto& vector = motionWindow[index]; totalMotion += std::hypot(vector.x, vector.y);
                if (index > 0) {
                    const auto& previous = motionWindow[index - 1];
                    if (previous.x * vector.x + previous.y * vector.y < 0) ++reversals;
                }
            }
            const bool jitterCandidate = motionWindow.size() >= 5 && reversals >= 3
                && totalMotion / motionWindow.size() >= .9;
            if (jitterCandidate) {
                if (!jitterRunActive) jitterFirstFrame = motionWindow.first().frame - 1;
                jitterRunActive = true; jitterEndFrame = frame + 1;
            }
        } else {
            flushJitter(); motionWindow.clear();
        }
        const double sharpness = laplacianVariance(values, size);
        const bool motionBlur = hasTranslation && (std::abs(dx) + std::abs(dy) >= 1) && sharpness < 500.0;
        if (motionBlur) {
            if (motionBlurStart < 0) motionBlurStart = frame - 1;
            motionBlurEnd = frame + 1;
        } else if (motionBlurStart >= 0) {
            flushMotionBlur(frame);
        }
        previousMotionThumbnail = thumbnail;
        const qint64 maximumLightPixels = pixels / 1000;
        qint64 lightPixels = 0;
        for (qint64 index = 0; index < pixels; ++index) {
            const auto value = values[index];
            const double luma = .2126 * value.red() + .7152 * value.green() + .0722 * value.blue();
            if (luma > 65535.0 * .005 && ++lightPixels > maximumLightPixels) break;
        }
        const bool nearBlack = lightPixels <= maximumLightPixels;
        if (nearBlack) { if (blackStart < 0) blackStart = frame; }
        else flushBlack(frame);

        const auto digest = nearBlack ? QByteArray{} : QCryptographicHash::hash(rgba64, QCryptographicHash::Sha256);
        const bool repeated = !nearBlack && !previousBlack && !previousDigest.isEmpty() && digest == previousDigest;
        if (repeated) {
            if (duplicateStart < 0) duplicateStart = frame - 1;
            duplicateEnd = frame + 1;
        } else flushDuplicate();
        previousDigest = digest; previousBlack = nearBlack;
    }
    flushBlack(endFrame); flushDuplicate(); flushJitter(); flushMotionBlur(endFrame);
    if (cancelled.load()) return fail(QStringLiteral("画面检查已取消，未保留部分报告。"));
    result.report = {{"state", "complete"}, {"firstFrame", firstFrame}, {"endFrame", endFrame},
        {"analyzedFrames", endFrame - firstFrame}, {"width", size.width()}, {"height", size.height()},
        {"findings", findings}, {"truncated", truncated},
        {"method", QStringLiteral("只扫描当前缩放后的 RGBA64 预览帧；黑帧阈值为 99.9% 像素亮度不高于 0.5%，相邻完全相同帧仅作保持／重复提示。全局位移在线性亮度 48×27 采样图上搜索 ±2 像素，最佳平均差不高于 18/255、相对次优差距至少 max(2,最佳值的 15%)，且单次幅度至少 0.75 像素才算有效；窗口内至少 5 次有效位移、3 次方向反转且平均幅度 0.9 像素才提示。运动模糊风险要求存在有效相邻位移且局部拉普拉斯方差低于 500（8 位亮度缩放采样）；它也可能是失焦或缩放损失，必须人工查看原画面。手持运动仍需人工区分。")}};
    result.success = true; return result;
}

QVariantMap analyzeSequencePreviewContext(const project::EditSequenceDraft& sequence,
    const QList<SequenceDecodedSource>& sources, const QList<SequenceSubtitleOverlay>& subtitles,
    qint64 firstFrame, qint64 endFrame)
{
    QVariantList findings;
    bool truncated = false;
    qint64 layoutComparisons = 0;
    const auto append = [&](QVariantMap finding) {
        if (findings.size() >= maximumFindings) { truncated = true; return false; }
        findings.append(std::move(finding));
        if (findings.size() >= maximumFindings) truncated = true;
        return true;
    };
    if (firstFrame < 0 || endFrame <= firstFrame || sequence.width <= 0 || sequence.height <= 0
        || sequence.frameRate.numerator <= 0 || sequence.frameRate.denominator <= 0)
        return {{"findings", findings}, {"truncated", false}, {"layoutComparisons", 0}};

    QHash<QString, const DecodedStreamProbe*> videoBySource;
    for (const auto& source : sources) if (source.probe.mediaType == "video")
        videoBySource.insert(source.assetId + QLatin1Char('\x1f') + QString::number(source.probe.streamIndex), &source.probe);

    // Report timeline intervals with no visible video clip separately from pixel-based
    // near-black findings. A black frame inside a clip may be intentional; a coverage gap
    // is an exact structural fact and can be reviewed at the sequence-frame level.
    QList<QPair<qint64, qint64>> pictureCoverage;
    QVariantList visibleVideoTrackIds;
    for (const auto& track : sequence.videoTracks) {
        if (!track.visible) continue;
        visibleVideoTrackIds.append(track.id);
        for (const auto& clip : track.clips) {
            const auto clipEnd = clip.startFrame + project::sequenceVideoFrameCount(clip, sequence.frameRate);
            const auto overlapFirst = std::max(firstFrame, clip.startFrame);
            const auto overlapEnd = std::min(endFrame, clipEnd);
            if (overlapFirst < overlapEnd) pictureCoverage.append({overlapFirst, overlapEnd});
        }
    }
    std::sort(pictureCoverage.begin(), pictureCoverage.end(), [](const auto& left, const auto& right) {
        return left.first == right.first ? left.second < right.second : left.first < right.first;
    });
    const auto addPictureGap = [&](qint64 gapFirst, qint64 gapEnd) {
        return append({{"rule", "picture_gap"}, {"firstFrame", gapFirst}, {"endFrame", gapEnd},
            {"sequenceFrame", gapFirst}, {"mediaType", "video"}, {"visibleVideoTrackIds", visibleVideoTrackIds},
            {"message", QStringLiteral("此区间没有可见画面片段覆盖；这是时间线空隙，不等同于素材内黑帧。若非有意留白，请检查相邻画面轨道和剪辑位置。")},
            {"requiresHumanReview", true}});
    };
    qint64 pictureCursor = firstFrame;
    for (const auto& coverage : pictureCoverage) {
        if (coverage.first > pictureCursor && !addPictureGap(pictureCursor, coverage.first))
            return {{"findings", findings}, {"truncated", truncated}, {"layoutComparisons", layoutComparisons}};
        pictureCursor = std::max(pictureCursor, coverage.second);
        if (pictureCursor >= endFrame) break;
    }
    if (pictureCursor < endFrame && !addPictureGap(pictureCursor, endFrame))
        return {{"findings", findings}, {"truncated", truncated}, {"layoutComparisons", layoutComparisons}};

    const long double sequenceAspect = static_cast<long double>(sequence.width) / sequence.height;
    QSet<QString> videoIds, audioIds;
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips) videoIds.insert(clip.id);
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) audioIds.insert(clip.id);
    for (const auto& group : sequence.syncGroups) {
        bool hasVideo = false, hasAudio = false;
        for (const auto& member : group.members) {
            hasVideo = hasVideo || videoIds.contains(member.contentId);
            hasAudio = hasAudio || audioIds.contains(member.contentId);
        }
        if (!hasVideo || !hasAudio) continue;
        for (const auto& state : project::sequenceSyncStates(sequence, group)) {
            if (state.status != QStringLiteral("drifted")) continue;
            const auto current = project::captureSequenceSyncPoint(sequence, state.contentId);
            if (!current) continue;
            const auto frame = media::frameAtBoundary(current->point.timeline, sequence.frameRate);
            if (frame < firstFrame || frame >= endFrame) continue;
            QVariantMap finding{{"rule", "sync_reference_drift"}, {"firstFrame", frame}, {"endFrame", frame + 1},
                {"sequenceFrame", frame}, {"clipId", state.contentId}, {"syncGroupId", group.id},
                {"syncGroupName", group.name}, {"syncReferenceId", group.referenceId},
                {"driftNumerator", state.drift.numerator}, {"driftDenominator", state.drift.denominator},
                {"requiresHumanReview", true}};
            finding.insert("message", QStringLiteral("已确认的视听同步组“%1”中，此片段相对原同步基准发生变化：%2 请核对实际画面与声音；该线索不判断口型或声学同步。")
                .arg(group.name).arg(state.message));
            if (videoIds.contains(state.contentId)) {
                const auto track = std::find_if(sequence.videoTracks.cbegin(), sequence.videoTracks.cend(), [&](const auto& value) {
                    return std::any_of(value.clips.cbegin(), value.clips.cend(), [&](const auto& clip) { return clip.id == state.contentId; });
                });
                if (track == sequence.videoTracks.cend()) continue;
                finding.insert("mediaType", "video"); finding.insert("trackId", track->id); finding.insert("trackName", track->name);
            } else {
                const auto track = std::find_if(sequence.audioTracks.cbegin(), sequence.audioTracks.cend(), [&](const auto& value) {
                    return std::any_of(value.clips.cbegin(), value.clips.cend(), [&](const auto& clip) { return clip.id == state.contentId; });
                });
                if (track == sequence.audioTracks.cend()) continue;
                finding.insert("mediaType", "audio"); finding.insert("trackId", track->id); finding.insert("trackName", track->name);
            }
            if (!append(std::move(finding)))
                return {{"findings", findings}, {"truncated", truncated}, {"layoutComparisons", layoutComparisons}};
        }
    }
    for (const auto& track : sequence.videoTracks) {
        if (!track.visible) continue;
        for (const auto& clip : track.clips) {
            const auto source = videoBySource.constFind(clip.source.assetId + QLatin1Char('\x1f') + QString::number(clip.source.streamIndex));
            if (source == videoBySource.cend()) continue;
            const auto video = (*source)->attributes.value("video").toObject();
            const auto aspectNumerator = video.value("aspectNumerator").toInt();
            const auto aspectDenominator = video.value("aspectDenominator").toInt();
            const auto sourceWidth = (*source)->width, sourceHeight = (*source)->height;
            if (sourceWidth <= 0 || sourceHeight <= 0 || aspectNumerator <= 0 || aspectDenominator <= 0) continue;
            const long double sourceAspect = static_cast<long double>(sourceWidth) * aspectNumerator
                / (static_cast<long double>(sourceHeight) * aspectDenominator);
            if (!std::isfinite(sourceAspect) || sourceAspect <= 0
                || std::abs(sourceAspect - sequenceAspect) / sequenceAspect <= 0.005L) continue;
            const auto clipFirst = std::max(firstFrame, clip.startFrame);
            const auto clipEnd = clip.startFrame + project::sequenceVideoFrameCount(clip, sequence.frameRate);
            const auto overlapEnd = std::min(endFrame, clipEnd);
            if (clipFirst >= overlapEnd) continue;
            if (!append({{"rule", "aspect_ratio_risk"}, {"firstFrame", clipFirst}, {"endFrame", overlapEnd},
                {"sequenceFrame", clipFirst}, {"sourceAssetId", clip.source.assetId}, {"clipId", clip.id},
                {"message", QStringLiteral("素材显示比例约 %1:1，与序列画幅 %2:%3 不同；当前适配可能留边或改变构图，请人工核对是否符合预期。")
                    .arg(double(sourceAspect), 0, 'f', 3).arg(sequence.width).arg(sequence.height)},
                {"requiresHumanReview", true}}))
                return {{"findings", findings}, {"truncated", truncated}, {"layoutComparisons", layoutComparisons}};
        }
    }

    struct LayoutItem { QRectF box; qint64 first, end; QString id, name; };
    QList<LayoutItem> subtitleBoxes;
    const FrameTime clock(sequence.frameRate);
    for (const auto& overlay : subtitles) for (const auto& cue : overlay.cues) {
        if (cue.firstSample < 0 || cue.endSample <= cue.firstSample) continue;
        const auto cueFirst = std::max(firstFrame, clock.frameAtSample(cue.firstSample, 48000));
        const auto cueEnd = std::min(endFrame, clock.frameAtSample(cue.endSample - 1, 48000) + 1);
        if (cueFirst >= cueEnd) continue;
        const auto& style = overlay.style;
        subtitleBoxes.append({QRectF(style.x, style.y, style.width, style.height), cueFirst, cueEnd,
            overlay.bindingId, cue.segmentId});
    }

    for (qsizetype i = 0; i < subtitleBoxes.size(); ++i) {
        for (qsizetype j = i + 1; j < subtitleBoxes.size(); ++j) {
            if (++layoutComparisons > maximumLayoutComparisons) { truncated = true; break; }
            const auto& left = subtitleBoxes[i]; const auto& right = subtitleBoxes[j];
            const auto overlapFirst = std::max(left.first, right.first), overlapEnd = std::min(left.end, right.end);
            if (left.id == right.id || overlapFirst >= overlapEnd || !left.box.intersects(right.box)) continue;
            if (!append({{"rule", "subtitle_overlap_risk"}, {"firstFrame", overlapFirst}, {"endFrame", overlapEnd},
                {"sequenceFrame", overlapFirst}, {"subtitleBindings", QVariantList{left.id, right.id}},
                {"subtitleSegments", QVariantList{left.name, right.name}},
                {"message", QStringLiteral("同一时间有两条字幕使用重叠的静态文字框；请在实际画面中核对是否遮挡或难以阅读。动画可能改变框的位置。")},
                {"requiresHumanReview", true}})) break;
        }
        if (truncated || findings.size() >= maximumFindings) break;
    }

    QList<LayoutItem> graphicBoxes;
    for (const auto& track : sequence.graphicTracks) if (track.visible) for (const auto& clip : track.clips) {
        if (clip.kind != "text" && clip.kind != "rectangle" && clip.kind != "ellipse") continue;
        const auto clipFirst = media::frameAtBoundary(clip.start, sequence.frameRate);
        const auto clipEnd = media::frameAtBoundary(clip.end, sequence.frameRate);
        const auto overlapFirst = std::max(firstFrame, clipFirst), overlapEnd = std::min(endFrame, clipEnd);
        if (overlapFirst >= overlapEnd) continue;
        graphicBoxes.append({QRectF(clip.x, clip.y, clip.width, clip.height), overlapFirst, overlapEnd, clip.id, track.name});
    }
    for (const auto& subtitle : subtitleBoxes) {
        for (const auto& graphic : graphicBoxes) {
            if (++layoutComparisons > maximumLayoutComparisons) { truncated = true; break; }
            const auto overlapFirst = std::max(subtitle.first, graphic.first), overlapEnd = std::min(subtitle.end, graphic.end);
            if (overlapFirst >= overlapEnd || !subtitle.box.intersects(graphic.box)) continue;
            if (!append({{"rule", "subtitle_graphic_overlap_risk"}, {"firstFrame", overlapFirst}, {"endFrame", overlapEnd},
                {"sequenceFrame", overlapFirst}, {"subtitleBinding", subtitle.id}, {"subtitleSegment", subtitle.name},
                {"graphicClip", graphic.id}, {"graphicTrack", graphic.name},
                {"message", QStringLiteral("字幕框与可见图形“%1”的静态设置区域重叠；未判断实际字形、透明度或动画轨迹，请人工查看是否遮挡重要内容。")
                    .arg(graphic.name)}, {"requiresHumanReview", true}})) break;
        }
        if (truncated || findings.size() >= maximumFindings) break;
    }
    return {{"findings", findings}, {"truncated", truncated}, {"layoutComparisons", layoutComparisons},
        {"aspectRelativeThreshold", 0.005},
        {"method", QStringLiteral("画面空隙按所选范围内所有可见视频轨道的片段覆盖区间取并集确定；素材显示比例按已核验的像素宽高与像素显示比例计算，相对序列画幅差异大于 0.5% 时提示。视听同步线索只报告已确认同步组成员相对保存基准的结构性偏移，不检测口型或声学同步。字幕碰撞只比较可见字幕／图形的静态归一化框与共同时间范围，最多比较 250000 对；不推断实际字形、动画位置或艺术意图。")}};
}
}
