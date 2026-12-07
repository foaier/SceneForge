#pragma once
#include "../project/projectdraft.h"
#include <atomic>

namespace sceneforge::media {
struct DialogueMediaCheckInput {
    QString root;
    QString text;
    QString language;
    project::DialogueAudioDraft audio;
    QVariantMap audioAsset;
    project::MediaAssetDraft video;
    project::MediaAssetDraft subtitle;
};
struct DialogueMediaCheckResult {
    bool success = false;
    QString error;
    QVariantMap report;
};
DialogueMediaCheckResult checkDialogueMedia(const DialogueMediaCheckInput& input, const std::atomic_bool& cancelled);
// 仅比较用户明确选定的一段字幕，不根据文字相似度自动认定关联。
QVariantMap compareDialogueSubtitle(const QVariantMap& report, int cueIndex);
// peers 只包含同一语言及时间零点下的其他字幕段，调用者排除被选中的段。
QVariantMap compareSubtitleTiming(const QVariantMap& report, const QVariantMap& cue, const QVariantList& peers);
} // 命名空间 sceneforge::media
