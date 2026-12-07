#include "waveassetio.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace sceneforge::media {
QString safeWaveAssetFile(const QString& root, const QString& relative)
{
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    const auto canonicalRoot = QFileInfo(root).canonicalFilePath();
    const auto path = QDir(root).filePath(relative);
    const auto canonicalParent = QFileInfo(QFileInfo(path).absolutePath()).canonicalFilePath();
    if (canonicalRoot.isEmpty() || canonicalParent.isEmpty()
        || !canonicalParent.startsWith(canonicalRoot + QLatin1Char('/'), sensitivity)
        || canonicalParent.compare(QDir(canonicalRoot).filePath(QFileInfo(relative).path()), sensitivity) != 0
        || QFileInfo(path).isSymLink()) return {};
    return path;
}
bool verifyWaveAssetDigest(const QString& path, const QString& expected, qint64 size, const std::atomic_bool& cancelled, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != size) { *error = QStringLiteral("录音原件缺失或长度已变化。"); return false; }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 read = 0;
    while (!file.atEnd()) {
        if (cancelled.load()) return false;
        const auto data = file.read(1024 * 1024);
        if (data.isEmpty()) { *error = QStringLiteral("录音读取不完整。"); return false; }
        read += data.size();
        if (read > size) { *error = QStringLiteral("录音在读取时发生变化。"); return false; }
        hash.addData(data);
    }
    if (read != size || QString::fromLatin1(hash.result().toHex()) != expected) {
        *error = QStringLiteral("录音内容与登记的原件不一致，已停止试听，请重新导入正确文件。");
        return false;
    }
    return true;
}
}
