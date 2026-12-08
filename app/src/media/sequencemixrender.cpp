#include "sequencemixrender.h"
#include "sequencemltaudiograph.h"
#include "pcmsample.h"
#include "../platform/mediatemporarydirectory.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace sceneforge::media {
bool writeSequenceMixPreview(const SequenceRenderSnapshot& snapshot, qint64 firstSample, qint64 endSample,
    const QString& destination, std::shared_ptr<std::atomic_bool> cancelled,
    SequenceMixReceipt* output, QString* error, qint64 maximumBytes,
    const std::function<void(qint64, qint64)>& progress)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    const auto channels = snapshot.sequence.channels;
    if (!output || !cancelled || firstSample < 0 || endSample <= firstSample
        || (channels != 1 && channels != 2)
        || maximumBytes <= 0 || maximumBytes > 2LL * 1024 * 1024 * 1024
        || endSample - firstSample > maximumBytes / (channels * 2))
        return fail(QStringLiteral("序列试听范围或输出空间限额无效。"));
    if (QFileInfo(destination).fileName() != "preview.pcm"
        || (!platform::isMediaTemporaryFile(destination, "sound-mix", false)
            && !platform::isMediaTemporaryFile(destination, "sequence-render", false)))
        return fail(QStringLiteral("序列试听目标不属于已登记的任务目录。"));
    if (QFileInfo::exists(destination)) return fail(QStringLiteral("序列试听目标已存在，未覆盖。"));
    try {
        SequenceMltAudioGraph graph;
        if (!graph.prepare(snapshot, cancelled, error)) return false;
        if (endSample > graph.contentSamples()) return fail(QStringLiteral("试听范围超出当前实际序列。"));
        const auto staging = destination + ".part";
        QFile file(staging);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(QStringLiteral("无法建立序列试听暂存文件。"));
        struct Cleanup {
            QFile& file;
            ~Cleanup() { file.close(); file.remove(); }
        } cleanup{file};
        const FrameTime clock(snapshot.sequence.frameRate);
        const qint64 frameEnd = clock.frameAtSample(endSample - 1, 48000) + 1;
        const qint64 total = endSample - firstSample;
        qint64 written = 0; PcmConversionStats conversion; double peak = 0;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (progress) progress(0, total);
        for (qint64 frame = clock.frameAtSample(firstSample, 48000); frame < frameEnd; ++frame) {
            SequenceAudioBlock block;
            if (!graph.readFrame(frame, &block, error)) return false;
            const auto begin = std::max(firstSample, block.firstSample);
            const auto end = std::min(endSample, block.firstSample + block.sampleCount);
            // 视频帧之外的采样不进入选区文件、峰值或限幅计数。
            const auto selected = block.pcm.mid((begin - block.firstSample) * channels * 4, (end - begin) * channels * 4);
            WaveAudioInfo format{channels, 48000, 32, channels * 4, end - begin, 0, selected.size()};
            format.floatingPoint = true;
            for (qsizetype offset = 0; offset < selected.size(); offset += 4)
                peak = std::max(peak, std::abs(double(std::bit_cast<float>(qFromLittleEndian<quint32>(selected.constData() + offset)))));
            QByteArray device; PcmConversionStats blockStats; QString failure;
            if (!convertDevicePcm(selected, format, &device, &blockStats, &failure, cancelled.get()))
                return fail(cancelled->load() ? QStringLiteral("序列试听准备已取消。") : failure);
            if (file.write(device) != device.size()) return fail(QStringLiteral("序列试听写入失败，请检查临时空间。"));
            hash.addData(device); written += end - begin; conversion.clippedSamples += blockStats.clippedSamples;
            if (progress) progress(written, total);
        }
        if (cancelled->load()) return fail(QStringLiteral("序列试听准备已取消。"));
        if (written != total || file.size() != total * channels * 2 || !file.flush())
            return fail(QStringLiteral("序列试听副本没有完整保存。"));
        file.close();
        if (!graph.finish(error)) return false;
        if (cancelled->load()) return fail(QStringLiteral("序列试听准备已取消。"));
        // 静态重命名不改变清理器中的暂存路径；失败不能删除已存在的目标。
        if (!QFile::rename(staging, destination)) return fail(QStringLiteral("无法发布序列试听副本，既有目标保持不变。"));
        *output = {firstSample, total, total * channels * 2, conversion.clippedSamples, peak, QString::fromLatin1(hash.result().toHex())};
        return true;
    } catch (const std::exception&) { return fail(QStringLiteral("序列试听准备异常，未发布部分结果。")); }
}
} // 命名空间 sceneforge::media
