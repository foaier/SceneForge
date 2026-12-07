#include "avprobeinput.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
}

namespace sceneforge::media {
QString probeRuntimeIdentity()
{
    requireProbe(AV_VERSION_MAJOR(avcodec_version()) == LIBAVCODEC_VERSION_MAJOR
        && AV_VERSION_MAJOR(avformat_version()) == LIBAVFORMAT_VERSION_MAJOR
        && AV_VERSION_MAJOR(avutil_version()) == LIBAVUTIL_VERSION_MAJOR,
        QStringLiteral("媒体运行库版本不兼容。"));
    QJsonObject identity{{"avcodec", static_cast<qint64>(avcodec_version())},
        {"avformat", static_cast<qint64>(avformat_version())}, {"avutil", static_cast<qint64>(avutil_version())}};
#ifdef Q_OS_WIN
    // 绑定本次进程实际加载的 DLL 所在文件；移动安装路径不改变探测修订。
    for (const auto& name : {QStringLiteral("avcodec-%1.dll").arg(LIBAVCODEC_VERSION_MAJOR),
            QStringLiteral("avformat-%1.dll").arg(LIBAVFORMAT_VERSION_MAJOR),
            QStringLiteral("avutil-%1.dll").arg(LIBAVUTIL_VERSION_MAJOR), QStringLiteral("swresample-6.dll")}) {
        const auto module = GetModuleHandleW(reinterpret_cast<LPCWSTR>(name.utf16()));
        wchar_t path[32768]{};
        const DWORD length = module ? GetModuleFileNameW(module, path, 32768) : 0;
        requireProbe(length > 0 && length < 32768, QStringLiteral("无法核验媒体运行库位置。"));
        QFile file(QString::fromWCharArray(path, static_cast<int>(length)));
        requireProbe(file.open(QIODevice::ReadOnly) && file.size() > 0 && file.size() <= 512LL * 1024 * 1024,
            QStringLiteral("无法读取媒体运行库身份。"));
        QCryptographicHash hash(QCryptographicHash::Sha256);
        requireProbe(hash.addData(&file), QStringLiteral("媒体运行库摘要读取失败。"));
        identity.insert(name, QString::fromLatin1(hash.result().toHex()));
    }
#else
    requireProbe(false, QStringLiteral("当前系统尚未接入可核验的媒体运行库。"));
#endif
    identity.insert("configuration", QString::fromLatin1(QCryptographicHash::hash(
        QByteArray(avcodec_configuration()) + avformat_configuration() + avutil_configuration(),
        QCryptographicHash::Sha256).toHex()));
    return QStringLiteral("ffmpeg-decoded-v1:") + QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(identity).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}
} // 命名空间 sceneforge::media
