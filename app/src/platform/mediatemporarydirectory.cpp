#include "mediatemporarydirectory.h"
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QUuid>
#include <algorithm>

namespace sceneforge::platform {
namespace {
const QString markerName = QStringLiteral(".sceneforge-media.json");
bool samePath(const QString& left, const QString& right)
{
#ifdef Q_OS_WIN
    return QDir::cleanPath(left).compare(QDir::cleanPath(right), Qt::CaseInsensitive) == 0;
#else
    return QDir::cleanPath(left) == QDir::cleanPath(right);
#endif
}
bool plainDirectory(const QString& path)
{
    const QFileInfo info(path);
    return info.isAbsolute() && info.isDir() && !info.isSymLink() && !info.isJunction()
        && samePath(info.absoluteFilePath(), info.canonicalFilePath());
}
bool plainFile(const QFileInfo& info)
{
    return info.isFile() && !info.isSymLink() && !info.isJunction()
        && samePath(info.absoluteFilePath(), info.canonicalFilePath());
}
bool validPurpose(const QString& purpose)
{
    return QStringList{"audio-decode", "media-check", "sound-mix", "speech-preview", "speech-engine", "video-preview", "media-probe", "media-extract", "video-proxy", "sequence-audio", "sequence-render", "sequence-picture", "sequence-motion", "sequence-export"}.contains(purpose);
}
bool validId(const QString& id)
{
    if (!id.startsWith("job-")) return false;
    const QUuid uuid(id.mid(4));
    return !uuid.isNull() && id.mid(4) == uuid.toString(QUuid::WithoutBraces);
}
bool payloadName(const QString& name, const QString& purpose)
{
    if (purpose == "media-probe") return name == "request.json";
    if (purpose == "media-extract") return QStringList{"request.json", "frame.png", "frame.png.part", "audio.wav", "audio.wav.part"}.contains(name);
    if (purpose == "video-proxy") return QStringList{"request.json", "proxy.mkv", "proxy.mkv.part"}.contains(name);
    if (purpose == "sequence-audio") return QStringList{"request.json", "decoded.wav", "decoded.wav.part"}.contains(name);
    if (purpose == "sequence-render") return QStringList{"request.json", "preview.pcm", "preview.pcm.part"}.contains(name);
    if (purpose == "sequence-picture") return QStringList{"request.json", "frames.rgba64", "frames.rgba64.part"}.contains(name);
    if (purpose == "sequence-motion") return QStringList{"request.json", "analysis.json", "analysis.json.part"}.contains(name);
    if (purpose == "sequence-export") return QStringList{"request.json", "output.mp4", "output.mp4.part", "output.wav.part", "progress.json"}.contains(name);
    if (purpose == "audio-decode") return QStringList{"original.wav", "original.mp3", "original.aac", "original.m4a", "decoded.wav"}.contains(name);
    if (purpose == "sound-mix") return name == "preview.pcm" || name == "preview.pcm.part";
    if (purpose == "speech-preview" || purpose == "speech-engine") return name == "speech.wav";
    if (purpose == "video-preview") return name == "frames.cache";
    if (purpose != "media-check" || !name.startsWith("original.")) return false;
    const auto extension = name.mid(9);
    return !extension.isEmpty() && extension.size() <= 12 && std::all_of(extension.cbegin(), extension.cend(), [](QChar ch) {
        return (ch >= u'a' && ch <= u'z') || (ch >= u'0' && ch <= u'9');
    });
}
QByteArray marker(const QString& id, const QString& purpose)
{
    return QJsonDocument(QJsonObject{{"owner", "SceneForge.MediaTemporaryDirectory"}, {"version", 1}, {"id", id}, {"purpose", purpose}}).toJson(QJsonDocument::Compact);
}
QString readPurpose(const QString& path, const QString& id)
{
    const auto filePath = QDir(path).filePath(markerName);
    const QFileInfo info(filePath);
    if (!plainFile(info) || info.size() > 2048) return {};
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(2049);
    if (bytes.size() > 2048) return {};
    const auto object = QJsonDocument::fromJson(bytes).object();
    const auto purpose = object.value("purpose").toString();
    if (!validPurpose(purpose) || bytes != marker(id, purpose)) return {};
    return purpose;
}
bool removeOwned(const QString& root, const QString& id, const QString& purpose, const std::atomic_bool& cancelled)
{
    const auto path = QDir(root).filePath(id);
    if (cancelled.load() || !plainDirectory(root) || !validId(id) || !plainDirectory(path) || readPurpose(path, id) != purpose) return false;
    // 先完整检查有限的平面内容；未知文件/目录/链接存在时整个目录保持原样。
    QStringList files;
    QDirIterator entries(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    while (entries.hasNext()) {
        if (cancelled.load() || files.size() > 8) return false;
        entries.next(); const auto info = entries.fileInfo();
        if (!plainFile(info)) return false;
        if (info.fileName() == markerName) continue;
        if (!payloadName(info.fileName(), purpose)) return false;
        files.append(info.fileName());
    }
    for (const auto& name : files) {
        if (cancelled.load() || !plainDirectory(root) || !plainDirectory(path) || readPurpose(path, id) != purpose) return false;
        const auto filePath = QDir(path).filePath(name);
        if (!plainFile(QFileInfo(filePath)) || !QFile::remove(filePath)) return false;
    }
    if (cancelled.load() || !plainDirectory(path) || readPurpose(path, id) != purpose) return false;
    if (!QFile::remove(QDir(path).filePath(markerName))) return false;
    return QDir(root).rmdir(id);
}
}
QString mediaTemporaryRoot()
{
    return QDir(QDir::tempPath()).absoluteFilePath(QStringLiteral("sceneforge-media-work-v1"));
}
bool isMediaTemporaryFile(const QString& path, const QString& purpose, bool mustExist)
{
    const QFileInfo file(path); const auto directory = file.dir();
    const auto root = directory.absoluteFilePath("..");
    if (!file.isAbsolute() || !validPurpose(purpose) || !payloadName(file.fileName(), purpose)
        || !samePath(root, mediaTemporaryRoot()) || !plainDirectory(root) || !plainDirectory(directory.absolutePath())
        || !validId(directory.dirName()) || readPurpose(directory.absolutePath(), directory.dirName()) != purpose
        || file.isSymLink() || file.isJunction()) return false;
    return file.exists() ? plainFile(file) : !mustExist;
}
MediaTemporaryDirectory::MediaTemporaryDirectory(const QString& purpose, const QString& root)
    : m_root(QDir::cleanPath(root)), m_purpose(purpose)
{
    if (!QDir::isAbsolutePath(root) || !validPurpose(purpose)) return;
    if (QFileInfo(m_root).isSymLink() || QFileInfo(m_root).isJunction()) return;
    if (!QFileInfo::exists(m_root) && !QDir().mkpath(m_root)) return;
    if (!plainDirectory(m_root)) return;
    m_id = "job-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_lock = std::make_unique<QLockFile>(QDir(m_root).filePath(m_id + ".lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0) || !QDir(m_root).mkdir(m_id)) return;
    const auto path = QDir(m_root).filePath(m_id);
    if (!plainDirectory(path)) return;
    QFile file(QDir(path).filePath(markerName));
    const auto bytes = marker(m_id, purpose);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { QDir(m_root).rmdir(m_id); return; }
    if (file.write(bytes) != bytes.size() || !file.flush()) {
        file.close(); QFile::remove(file.fileName()); QDir(m_root).rmdir(m_id); return;
    }
    file.close(); m_path = path;
}
MediaTemporaryDirectory::~MediaTemporaryDirectory()
{
    if (isValid()) {
        const std::atomic_bool cancelled(false);
        if (!removeOwned(m_root, m_id, m_purpose, cancelled)) qWarning("Media temporary cleanup retained a task directory for later inspection.");
    }
}
QString MediaTemporaryDirectory::filePath(const QString& name) const
{
    return isValid() && payloadName(name, m_purpose) ? QDir(m_path).filePath(name) : QString{};
}
MediaTemporaryCleanupResult cleanupMediaTemporaryDirectories(const QString& root, const std::atomic_bool& cancelled, const std::function<void()>& progress)
{
    MediaTemporaryCleanupResult result;
    if (cancelled.load()) { result.cancelled = true; return result; }
    if (!QDir::isAbsolutePath(root)) { result.error = QStringLiteral("临时媒体目录不是有效的绝对路径，未清理。"); return result; }
    if (!QFileInfo::exists(root) && !QFileInfo(root).isSymLink() && !QFileInfo(root).isJunction()) { result.complete = true; return result; }
    if (!plainDirectory(root)) { result.error = QStringLiteral("临时媒体目录的位置或类型已变化，未清理。"); return result; }
    QElapsedTimer timer; timer.start();
    QDirIterator entries(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    int visited = 0;
    while (entries.hasNext()) {
        if (cancelled.load()) { result.cancelled = true; return result; }
        if (++visited > 4096 || timer.elapsed() >= 30000) { result.error = QStringLiteral("本次清理达到扫描限额，尚未完整检查，可稍后重试。"); return result; }
        entries.next(); const auto info = entries.fileInfo(); const auto id = info.fileName();
        // 相邻锁只由锁对象管理；无登记的旧版本临时文件不按前缀猜测后删除。
        if (id.endsWith(".lock") && validId(id.chopped(5))) continue;
        ++result.inspected;
        if (!validId(id) || !plainDirectory(info.absoluteFilePath())) { ++result.retained; continue; }
        const auto purpose = readPurpose(info.absoluteFilePath(), id);
        if (purpose.isEmpty()) { ++result.retained; continue; }
        const auto lockPath = QDir(root).filePath(id + ".lock");
        const QFileInfo lockInfo(lockPath);
        if (lockInfo.isSymLink() || lockInfo.isJunction() || (lockInfo.exists() && !plainFile(lockInfo))) { ++result.retained; continue; }
        QLockFile lock(lockPath); lock.setStaleLockTime(0);
        if (!lock.tryLock(0)) {
            if (lock.error() == QLockFile::LockFailedError) ++result.active;
            else ++result.retained;
            continue;
        }
        if (removeOwned(root, id, purpose, cancelled)) ++result.removed;
        else ++result.retained;
        if (progress) progress();
    }
    result.cancelled = cancelled.load(); result.complete = !result.cancelled;
    return result;
}
}
