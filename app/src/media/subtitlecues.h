#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <atomic>

namespace sceneforge::media {
struct SubtitleCue {
    int index = 0;
    QString identifier;
    qint64 startMilliseconds = 0;
    qint64 endMilliseconds = 0;
    QString text;
};
struct SubtitleCueResult {
    bool success = false;
    QString error;
    QList<SubtitleCue> cues;
};
// 仅解析有界 UTF-8 纯文本 SRT/WebVTT；无法解释的语法必须报错，不能静默丢弃。
SubtitleCueResult readSubtitleCues(const QByteArray& bytes, const QString& format, const std::atomic_bool& cancelled);
// Export only the deliberately supported plain-text subset. This makes format loss explicit
// instead of silently flattening markup or cue-position settings.
bool writeSubtitleCues(const QList<SubtitleCue>& cues, const QString& format,
                       QByteArray* bytes, QString* error);
QString subtitleCueTimestamp(qint64 milliseconds, const QString& format);
} // 命名空间 sceneforge::media
