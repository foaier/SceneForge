#pragma once
#include <QList>
#include <QString>
#include <QVariantMap>
#include <atomic>
#include <functional>

namespace sceneforge::platform {
struct NativeSpeechVoice {
    QString id, name, language, engineId;
    bool operator==(const NativeSpeechVoice&) const = default;
};
struct NativeSpeechVoices {
    QList<NativeSpeechVoice> voices;
    QString error;
};
struct NativeSpeechResult {
    bool success = false;
    bool cancelled = false;
    QString error;
    NativeSpeechVoice voice;
    qint64 bytes = 0;
};
// 只枚举已安装的 Windows Microsoft 桌面声音；第三方/在线引擎不属于此本机入口。
NativeSpeechVoices installedNativeSpeechVoices(const std::atomic_bool& cancelled);
// 仅向新 WAV 文件合成普通文本，不打开音频输出设备，也不解析用户 XML。
NativeSpeechResult synthesizeNativeSpeech(const NativeSpeechVoice& voice, const QString& text, int rate,
    const QString& destination, const std::atomic_bool& cancelled, const std::function<void()>& progress = {});
// 可选的逐句控制由固定标签编码；原文和替代读法始终作为文字，不执行用户提供的标记。
NativeSpeechResult synthesizeNativeSpeechPlan(const NativeSpeechVoice& voice, const QString& text, int rate,
    const QVariantMap& plan, const QString& destination, const std::atomic_bool& cancelled, const std::function<void()>& progress = {});
} // 命名空间 sceneforge::platform
