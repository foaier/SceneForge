#pragma once
#include "projectdraft.h"
#include "../media/sequencesubtitleoverlay.h"
#include <QSet>

namespace sceneforge::project {
struct SequenceInputIssue {
    QString clipId, code, message;
};
// 登记及来源关系快照；仍须核验真实文件、探测修订及解码能力，不能据此开始播放。
struct SequenceInputPlan {
    EditSequenceDraft sequence;
    QList<MediaAssetDraft> assets;
    QList<QVariantMap> images;
    QList<SequenceInputIssue> issues;
    QByteArray contextDigest;
    QSet<QString> duckedClipIds;
    QList<media::SequenceSubtitleOverlay> subtitles{};
};
// 失败不覆盖已有计划；关系缺失保留警告，媒体登记缺失/摘要改变则无法封存原件。
bool collectSequenceInputs(const ProjectDraft& draft, const QString& versionId,
    SequenceInputPlan* output, QString* error);
} // 命名空间 sceneforge::project
