#include "sequencepicturerender.h"
#include "sequencemltvideograph.h"
#include "../platform/mediatemporarydirectory.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <exception>

namespace sceneforge::media {
bool writeSequencePicturePreview(const SequencePictureRequest& request, const QString& destination,
    std::shared_ptr<std::atomic_bool> cancelled, SequencePictureReceipt* output, QString* error,
    const std::function<void(qint64, qint64)>& progress)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || !cancelled || !validSequencePictureRange(request)) return fail(QStringLiteral("序列画面范围或输出限额无效。"));
    if (QFileInfo(destination).fileName() != "frames.rgba64"
        || !platform::isMediaTemporaryFile(destination, "sequence-picture", false))
        return fail(QStringLiteral("画面目标不属于已登记任务目录。"));
    if (QFileInfo::exists(destination)) return fail(QStringLiteral("画面目标已存在，未覆盖。"));
    try {
        SequenceMltVideoGraph graph;
        if (!graph.prepare(request.snapshot, cancelled, error, sequencePictureSize(request), request.multicamGroupId)) return false;
        if (request.endFrame > graph.frameCount()) return fail(QStringLiteral("画面选区超出当前实际序列。"));
        const auto staging = destination + ".part"; QFile file(staging);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(QStringLiteral("无法建立画面暂存文件。"));
        struct Cleanup { QFile& file; ~Cleanup() { file.close(); file.remove(); } } cleanup{file};
        SequencePictureReceipt result;
        result.firstFrame = request.firstFrame; result.frameCount = request.endFrame - request.firstFrame;
        result.width = sequencePictureSize(request).width(); result.height = sequencePictureSize(request).height();
        const qint64 frameBytes = qint64(result.width) * result.height * 8;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (progress) progress(0, result.frameCount);
        for (qint64 position = request.firstFrame; position < request.endFrame; ++position) {
            SequenceVideoFrame frame;
            if (!graph.readFrame(position, &frame, error)) return false;
            if (frame.position != position || frame.width != result.width || frame.height != result.height || frame.rgba64.size() != frameBytes)
                return fail(QStringLiteral("渲染画面身份或尺寸不符。"));
            if (file.write(frame.rgba64) != frameBytes) return fail(QStringLiteral("画面写入失败，请检查临时空间。"));
            result.byteCount += frameBytes; hash.addData(frame.rgba64);
            result.frameSha256.append(QString::fromLatin1(QCryptographicHash::hash(frame.rgba64, QCryptographicHash::Sha256).toHex()));
            if (progress) progress(position - request.firstFrame + 1, result.frameCount);
        }
        if (cancelled->load()) return fail(QStringLiteral("画面渲染已取消。"));
        if (result.byteCount != result.frameCount * frameBytes || file.size() != result.byteCount || !file.flush())
            return fail(QStringLiteral("画面副本没有完整保存。"));
        file.close();
        if (!graph.finish(error)) return false;
        if (cancelled->load()) return fail(QStringLiteral("画面渲染已取消。"));
        result.sha256 = QString::fromLatin1(hash.result().toHex());
        if (!QFile::rename(staging, destination)) return fail(QStringLiteral("无法发布画面副本，既有目标保持不变。"));
        *output = std::move(result); return true;
    } catch (const std::exception&) { return fail(QStringLiteral("画面渲染异常，未发布部分结果。")); }
}
} // 命名空间 sceneforge::media
