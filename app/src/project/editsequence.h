#pragma once

#include "../media/frametime.h"
#include "../media/frameboundary.h"
#include "sequenceannotation.h"
#include "sequencecontentgroup.h"
#include "sequencegraphic.h"
#include "sequencewindow.h"
#include "sequencesyncgroup.h"
#include "sequenceproductionrecord.h"
#include "sequencemulticamgroup.h"
#include "sequencevideoeffect.h"
#include "sequencevideoretime.h"
#include "sequencevideotransition.h"
#include "sequencesubtitlestyle.h"
#include "sequenceaudioautomation.h"
#include "sequenceaudioeffect.h"
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace sceneforge::project {

// 不含路径或引擎对象；真实播放前仍须按资产摘要和探测修订重新解析来源。
struct SequenceSource {
    QString assetId, sha256, probeRevisionId;
    int streamIndex = 0;
    bool operator==(const SequenceSource&) const = default;
};

struct SequenceVideoClip {
    QString id, shotId;
    SequenceSource source;
    media::FrameRate sourceRate;
    qint64 sourceFrameCount = 0;
    qint64 sourceIn = 0, sourceOut = 0, startFrame = 0;
    // 0 表示按素材时长向上覆盖；换帧率时保存按共同边界对齐的占用帧数。
    qint64 timelineFrames = 0;
    std::optional<SequenceVideoTiming> timing = std::nullopt;
    std::optional<SequenceVideoWindow> window = std::nullopt;
    std::optional<SequenceMulticamOrigin> multicam = std::nullopt;
    QList<SequenceVideoEffect> effects = {};
    std::optional<SequenceVideoRetime> retime = std::nullopt;
    bool operator==(const SequenceVideoClip&) const = default;
};

struct SequenceAudioClip {
    QString id, dialogueId, soundCueId, candidateId;
    SequenceSource source;
    int sourceSampleRate = 48000;
    qint64 sourceSampleCount = 0;
    qint64 sourceIn = 0, sourceOut = 0, startSample = 0;
    double gainDb = 0;
    bool muted = false;
    std::optional<SequenceAudioWindow> window = std::nullopt;
    std::optional<SequenceAudioAutomation> automation{};
    bool operator==(const SequenceAudioClip&) const = default;
};

struct SequenceVideoTrack {
    QString id, name;
    bool visible = true;
    QList<SequenceVideoClip> clips;
    bool operator==(const SequenceVideoTrack&) const = default;
};

struct SequenceAudioTrack {
    QString id, name;
    bool muted = false;
    QList<SequenceAudioClip> clips;
    std::optional<media::AudioEnvelope> automation{};
    QList<SequenceAudioEffect> effects{};
    bool operator==(const SequenceAudioTrack&) const = default;
};

// 跨分集／语言复用时固定来源范围；省略时沿用本集同语言的旧规则。
struct SequenceSubtitleOrigin {
    QString episodeId, language;
    bool operator==(const SequenceSubtitleOrigin&) const = default;
};
// 字幕仍独立保存正文；此处只记录已确认的来源范围和到实际序列采样坐标的映射。
struct SequenceSubtitleBinding {
    QString id, trackId, trackRevisionId, timelineDigest;
    qint64 sourceInMilliseconds = 0, sourceOutMilliseconds = 0, startSample = 0;
    // 列表顺序决定同时显示时的上下顺序；隐藏不删除来源或重新确认时间映射。
    bool visible = true;
    std::optional<SequenceSubtitleOrigin> origin = std::nullopt;
    std::optional<SequenceSubtitleStyle> style{};
    bool operator==(const SequenceSubtitleBinding&) const = default;
};

// 表示一份明确的剪辑版本；轨道/片段身份在该版本内唯一，可跨版本比较。
// 修改产生新 revisionId；复制版本保留逻辑序列/片段身份，并生成独立 versionId。
struct EditSequenceDraft {
    QString sequenceId, versionId, revisionId, episodeId, parentVersionId;
    QString name, language;
    media::FrameRate frameRate;
    int width = 1920, height = 1080, sampleRate = 48000;
    int channels = 2;
    QList<SequenceVideoTrack> videoTracks;
    QList<SequenceAudioTrack> audioTracks;
    QList<SequenceSubtitleBinding> subtitleBindings;
    QList<SequenceAnnotation> annotations = {};
    QList<SequenceContentGroup> groups = {};
    QList<SequenceGraphicTrack> graphicTracks = {};
    QStringList lockedIds = {};
    QList<SequenceSyncGroup> syncGroups = {};
    QList<SequenceProductionRecord> productionRecords = {};
    QList<SequenceMulticamGroup> multicamGroups = {};
    QList<SequenceVideoTransition> videoTransitions = {};
    bool operator==(const EditSequenceDraft&) const = default;
};

// 仅校验结构与时间约束；不证明文件存在、实际媒体探测正确或引擎支持播放。
bool validateEditSequence(const EditSequenceDraft& sequence, QString* error);
qint64 sequenceVideoFrameCount(const SequenceVideoClip& clip, media::FrameRate rate);
qint64 sequenceAudioSampleCount(const SequenceAudioClip& clip);
// 失败不修改传入版本；调用方提供完整旧修订，避免旧窗口覆盖新编辑。
bool replaceSequenceVideoClips(EditSequenceDraft* sequence, const QString& expectedRevision,
    const QString& trackId, const QList<SequenceVideoClip>& clips, QString* error);
bool replaceSequenceAudioClips(EditSequenceDraft* sequence, const QString& expectedRevision,
    const QString& trackId, const QList<SequenceAudioClip>& clips, QString* error);
bool forkEditSequenceVersion(const EditSequenceDraft& source, const QString& name,
    EditSequenceDraft* output, QString* error);

} // 命名空间 sceneforge::project
