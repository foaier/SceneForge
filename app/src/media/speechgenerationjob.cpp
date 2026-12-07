#include "speechgenerationjob.h"
#include "waveassetio.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>

namespace sceneforge::media {
SpeechPreview generateSpeechPreview(const platform::NativeSpeechVoice& voice, const QString& text, int rate, const std::atomic_bool& cancelled, const QVariantMap& plan)
{
    SpeechPreview result;
    result.directory = std::make_shared<platform::MediaTemporaryDirectory>(QStringLiteral("speech-preview"));
    if (!result.directory->isValid()) { result.error = QStringLiteral("无法创建语音预览目录。"); return result; }
    result.path = result.directory->filePath("speech.wav");
    const auto generated = platform::synthesizeNativeSpeechPlan(voice, text, rate, plan, result.path, cancelled);
    if (!generated.success) { result.error = generated.error; return result; }
    QFile file(result.path); QCryptographicHash digest(QCryptographicHash::Sha256);
    if (cancelled.load() || !probeWaveAudio(result.path, &result.format, &result.error)) return result;
    if (!file.open(QIODevice::ReadOnly) || !digest.addData(&file)) { result.error = QStringLiteral("无法校验生成的预览文件。"); return result; }
    result.bytes = file.size(); result.sha256 = QString::fromLatin1(digest.result().toHex());
    result.provenance = {{"backend", "windows_sapi_desktop"}, {"voiceId", voice.id}, {"voiceName", voice.name},
        {"voiceLanguage", voice.language}, {"engineId", voice.engineId}, {"rate", rate},
        {"generatedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}, {"limitationsAcknowledged", true}};
    if (!plan.isEmpty()) result.provenance.insert("speechPlan", plan);
    return result;
}
DialogueAudioJobResult retainSpeechPreview(const QString& root, const SpeechPreview& preview, const std::atomic_bool& cancelled)
{
    DialogueAudioJobResult result;
    if (!verifyWaveAssetDigest(preview.path, preview.sha256, preview.bytes, cancelled, &result.error)) return result;
    result = importDialogueRecording(root, preview.path, cancelled);
    if (!result.success) return result;
    if (result.asset.sha256 != preview.sha256 || result.asset.fileSize != preview.bytes || result.format != preview.format || cancelled.load()) {
        result.success = false; result.error = QStringLiteral("预览在保留期间变化，候选未写入。");
        return result;
    }
    result.asset.sourceType = QStringLiteral("generated");
    return result;
}
DialogueAudioJobResult readSpeechPreview(const SpeechPreview& preview, const std::atomic_bool& cancelled)
{
    DialogueAudioJobResult result;
    if (!verifyWaveAssetDigest(preview.path, preview.sha256, preview.bytes, cancelled, &result.error) || cancelled.load()
        || !readWaveAudioFrames(preview.path, preview.format, 0, preview.format.frameCount, &result.pcm, &result.error)
        || !verifyWaveAssetDigest(preview.path, preview.sha256, preview.bytes, cancelled, &result.error)) return result;
    result.format = preview.format; result.success = !cancelled.load();
    return result;
}
}
