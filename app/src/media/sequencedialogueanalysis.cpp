#include "sequencedialogueanalysis.h"
#include "sequenceaudioreader.h"
#include <algorithm>
#include <cmath>
#include <exception>

namespace sceneforge::media {
SignalAnalysisResult analyzeSequenceDialogueBalance(const SequenceRenderSnapshot& snapshot,
    qint64 firstSample, qint64 endSample, const std::atomic_bool& cancelled)
{
    SignalAnalysisResult result;
    if (cancelled.load()) return result;
    if (firstSample < 0 || endSample <= firstSample || endSample > 86400LL * 48000) {
        result.error = QStringLiteral("对白电平检查范围无效。"); return result;
    }
    try {
        SequenceAudioReader reader(std::make_shared<const SequenceRenderSnapshot>(snapshot));
        QVariantList findings;
        bool truncated = false;
        qint64 runStart = -1, runEnd = 0, windows = 0;
        double dialoguePower = 0, backgroundPower = 0;
        const auto flush = [&] {
            if (windows >= 3) {
                if (findings.size() < 100) {
                    const auto voiceDb = 10.0 * std::log10(dialoguePower / double(windows));
                    const auto bedDb = 10.0 * std::log10(backgroundPower / double(windows));
                    const auto marginDb = voiceDb - bedDb;
                    findings.append(QVariantMap{
                        {"rule", "dialogue_masking_risk"}, {"firstSample", runStart}, {"endSample", runEnd},
                        {"dialogueDbfs", voiceDb}, {"backgroundDbfs", bedDb}, {"marginDb", marginDb},
                        {"message", QStringLiteral("背景声音可能遮盖对白：对白 RMS %1 dBFS，背景 RMS %2 dBFS，相差 %3 dB；连续至少 300 ms 低于 6 dB 差值。已计入音量、声像、自动化与对白避让，未计入轨道处理器；请对照处理后混音试听，不代表语音可懂度结论。")
                            .arg(voiceDb, 0, 'f', 1).arg(bedDb, 0, 'f', 1).arg(marginDb, 0, 'f', 1)}});
                }
                else truncated = true;
            }
            runStart = -1; windows = 0; dialoguePower = backgroundPower = 0;
        };
        const bool hasDialogue = std::any_of(snapshot.sequence.audioTracks.cbegin(), snapshot.sequence.audioTracks.cend(), [](const auto& track) {
            return !track.muted && std::any_of(track.clips.cbegin(), track.clips.cend(), [](const auto& clip) {
                return !clip.muted && !clip.dialogueId.isEmpty();
            });
        });
        // Use only complete windows on the absolute 100 ms timeline grid.
        for (qint64 first = ((firstSample + 4799) / 4800) * 4800; hasDialogue && first + 4800 <= endSample; first += 4800) {
            if (cancelled.load()) return result;
            std::vector<StereoSample> dialogue(4800, {0,0}), background(4800, {0,0});
            for (int track = 0; track < snapshot.sequence.audioTracks.size(); ++track) {
                if (snapshot.sequence.audioTracks[track].muted) continue;
                for (const auto role : {SequenceAudioReader::Role::Dialogue, SequenceAudioReader::Role::Background}) {
                    std::vector<StereoSample> block;
                    if (!reader.readTrack(track, first, 4800, cancelled, &block, &result.error, role)) return result;
                    auto& sum = role == SequenceAudioReader::Role::Dialogue ? dialogue : background;
                    for (size_t i = 0; i < sum.size(); ++i) for (int channel = 0; channel < 2; ++channel)
                        sum[i][channel] += block[i][channel];
                }
            }
            double voice = 0, bed = 0;
            for (size_t i = 0; i < dialogue.size(); ++i) {
                const auto power = [&](const StereoSample& sample) {
                    return snapshot.sequence.channels == 1 ? std::pow((sample[0] + sample[1]) * .5, 2)
                        : (sample[0] * sample[0] + sample[1] * sample[1]) * .5;
                };
                voice += power(dialogue[i]); bed += power(background[i]);
            }
            voice /= 4800; bed /= 4800;
            if (!std::isfinite(voice) || !std::isfinite(bed)) {
                result.error = QStringLiteral("对白电平检查遇到非有限混音。"); return result;
            }
            if (voice >= 1e-5 && bed > voice * std::pow(10.0, -.6)) {
                if (runStart < 0) runStart = first;
                runEnd = first + 4800; ++windows; dialoguePower += voice; backgroundPower += bed;
            } else flush();
        }
        flush();
        if (cancelled.load()) return result;
        result.report = {{"findings", findings}, {"truncated", truncated}, {"hasDialogue", hasDialogue},
            {"method", QStringLiteral("处理器前对白／背景 RMS，包含增益、声像、自动化、对白避让；100 ms 完整窗，连续至少 300 ms；对白至少 −50 dBFS，背景距对白不足 6 dB；不判断语音内容、频谱掩蔽或处理后可懂度。")}};
        result.success = true;
    } catch (const std::exception&) { result.error = QStringLiteral("对白电平检查失败，未保留部分结果。"); }
    return result;
}
}
