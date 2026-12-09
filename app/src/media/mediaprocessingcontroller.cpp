#include "mediaprocessingcontroller.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>
#include <limits>

namespace sceneforge::media {
namespace {
constexpr qint64 maximumInputBytes = 8LL * 1024 * 1024 * 1024;
constexpr qint64 maximumOutputBytes = 8LL * 1024 * 1024 * 1024;
constexpr int maximumItems = 128;

bool fail(QString* error, const QString& value)
{
    if (error) *error = value;
    return false;
}

bool hashFile(const QString& path, qint64 expectedSize, QString* digest, QString* error,
    const std::atomic_bool* cancelled = nullptr)
{
    QFile file(path);
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.isJunction() || info.size() != expectedSize
        || expectedSize <= 0 || expectedSize > maximumOutputBytes || !file.open(QIODevice::ReadOnly))
        return fail(error, QStringLiteral("媒体文件不存在、是链接、大小变化或超出 8 GiB 上限。"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 total = 0;
    while (!file.atEnd()) {
        if (cancelled && cancelled->load()) return fail(error, QStringLiteral("媒体处理已取消。"));
        const QByteArray block = file.read(1024 * 1024);
        if (block.isEmpty() || block.size() > expectedSize - total)
            return fail(error, QStringLiteral("媒体摘要读取失败或长度变化。"));
        total += block.size();
        hash.addData(block);
    }
    if (total != expectedSize || file.size() != expectedSize || file.error() != QFileDevice::NoError)
        return fail(error, QStringLiteral("媒体文件在核验期间发生变化。"));
    if (digest) *digest = QString::fromLatin1(hash.result().toHex());
    return true;
}

QString extensionFor(const QString& format, const QString& fallback)
{
    const QString value = format.trimmed().toLower();
    if (value == "mp4" || value == "mov" || value == "mkv" || value == "webm" || value == "wav")
        return value;
    return fallback.toLower();
}

QString formatFor(const QString& extension)
{
    if (extension == "mov") return "mov";
    if (extension == "mkv") return "matroska";
    if (extension == "webm") return "webm";
    if (extension == "wav") return "wav";
    return "mp4";
}

bool writeManifest(const QString& path, const QJsonObject& object, QString* error)
{
    const QFileInfo target(path);
    if (target.exists() || target.isSymLink() || target.isJunction() || !target.dir().exists())
        return fail(error, QStringLiteral("来源登记目标已存在或目录不可写；不会覆盖已有登记。"));
    QSaveFile file(path);
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (bytes.size() > 1024 * 1024 || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()
        || !file.commit())
        return fail(error, QStringLiteral("无法原子写入来源与授权登记。"));
    return true;
}

QString uniquePartPath(const QString& destination)
{
    return destination + QStringLiteral(".sceneforge-part-")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool runFfmpeg(const QString& executable, const QStringList& arguments, const QString& workingDirectory,
    const std::atomic_bool& cancelled, QString* error)
{
    QProcess process;
    process.setWorkingDirectory(workingDirectory);
    process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    process.start(executable, arguments);
    if (!process.waitForStarted(5000)) return fail(error, QStringLiteral("无法启动媒体处理工作进程。"));
    while (process.state() != QProcess::NotRunning) {
        if (cancelled.load()) {
            process.kill();
            process.waitForFinished(5000);
            return fail(error, QStringLiteral("媒体处理已取消，当前项目没有发布部分输出。"));
        }
        process.waitForFinished(100);
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const QString detail = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        return fail(error, detail.isEmpty() ? QStringLiteral("媒体处理工作进程失败。")
            : QStringLiteral("媒体处理失败：%1").arg(detail.left(2048)));
    }
    return true;
}

QStringList commonArguments()
{
    return {QStringLiteral("-nostdin"), QStringLiteral("-hide_banner"), QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-y"), QStringLiteral("-threads"), QStringLiteral("2")};
}

} // namespace

struct MediaProcessingController::Prepared {
    QString operation;
    QVariantMap options;
    QVariantList items;
    QString outputDirectory;
    bool requiresConfirmation = false;
};

struct MediaProcessingController::Outcome {
    QVariantList rows;
    QVariantMap report;
    QString error;
    bool cancelled = false;
};

MediaProcessingController::MediaProcessingController(QObject* parent, QString ffmpegPath)
    : QObject(parent), m_ffmpeg(std::move(ffmpegPath))
{
    if (m_ffmpeg.isEmpty()) {
        const QString fromEnvironment = qEnvironmentVariable("SCENEFORGE_FFMPEG_EXECUTABLE");
        m_ffmpeg = fromEnvironment.isEmpty() ? QDir(QCoreApplication::applicationDirPath()).filePath("ffmpeg.exe") : fromEnvironment;
    }
    connect(this, &MediaProcessingController::progressRequested, this,
        [this](int value, const QString& text) { if (busy()) { m_progress = std::clamp(value, 0, 100); m_message = text; emit changed(); } },
        Qt::QueuedConnection);
}

MediaProcessingController::~MediaProcessingController()
{
    if (m_thread) {
        m_cancelled->store(true);
        m_thread->wait();
        delete m_thread;
    }
}

bool MediaProcessingController::validateSource(const QString& path, qint64* size, QString* error) const
{
    const QFileInfo file(path);
    if (!file.isAbsolute() || !file.isFile() || file.isSymLink() || file.isJunction()
        || file.absoluteFilePath() != file.canonicalFilePath() || file.size() <= 0 || file.size() > maximumInputBytes)
        return fail(error, QStringLiteral("输入必须是本机目录中的普通媒体文件，且不超过 8 GiB。"));
    if (size) *size = file.size();
    return true;
}

QVariantMap MediaProcessingController::prepare(const QVariantList& sources, const QVariantMap& options)
{
    if (busy()) return {{"ok", false}, {"error", QStringLiteral("已有媒体处理任务正在运行。")}};
    reset();
    QString error;
    const QString operation = options.value(QStringLiteral("operation")).toString().trimmed();
    if (!QStringList{"convert", "concat", "mixAudio", "replaceAudio"}.contains(operation))
        return {{"ok", false}, {"error", QStringLiteral("请选择受支持的媒体处理操作。")}};
    if (sources.isEmpty() || sources.size() > maximumItems)
        return {{"ok", false}, {"error", QStringLiteral("一次媒体处理须包含 1–128 个输入项目。")}};
    const QString directory = QFileInfo(options.value(QStringLiteral("outputDirectory")).toString()).absoluteFilePath();
    const QFileInfo outputDir(directory);
    if (directory.isEmpty() || !outputDir.isDir() || outputDir.isSymLink() || outputDir.isJunction()
        || directory.compare(outputDir.canonicalFilePath(), Qt::CaseInsensitive) != 0)
        return {{"ok", false}, {"error", QStringLiteral("输出目录必须是已存在的本机普通目录。")}};
    if (operation == "convert" && options.value(QStringLiteral("format")).toString().isEmpty())
        return {{"ok", false}, {"error", QStringLiteral("格式转换需要明确输出格式。")}};
    auto prepared = std::make_shared<Prepared>();
    prepared->operation = operation; prepared->options = options; prepared->outputDirectory = directory;
    QVariantList rows;
    for (int index = 0; index < sources.size(); ++index) {
        const QVariantMap source = sources.at(index).toMap();
        const QString path = source.value(QStringLiteral("path")).toString();
        qint64 size = 0;
        if (!validateSource(path, &size, &error)) return {{"ok", false}, {"error", error}};
        QVariantMap row{{"index", index}, {"source", path}, {"sourceBytes", size}, {"state", "pending"}};
        if (operation == "convert") {
            QString destination = source.value(QStringLiteral("destination")).toString();
            if (destination.isEmpty()) destination = QDir(directory).filePath(QFileInfo(path).completeBaseName()
                + QStringLiteral("-converted.") + extensionFor(options.value(QStringLiteral("format")).toString(), "mp4"));
            row.insert("destination", QFileInfo(destination).absoluteFilePath());
        }
        if (operation == "replaceAudio") {
            const QString audio = source.value(QStringLiteral("audioPath")).toString();
            if (!validateSource(audio, nullptr, &error)) return {{"ok", false}, {"error", error}};
            row.insert("audioPath", audio);
        }
        rows.append(row);
    }
    if (operation != "convert") {
        const QString requested = options.value(QStringLiteral("destination")).toString();
        if (requested.isEmpty()) return {{"ok", false}, {"error", QStringLiteral("该操作需要明确输出文件。")}};
        const QFileInfo target(requested);
        if (!target.isAbsolute() || target.dir().canonicalPath().isEmpty() || target.exists()
            || target.isSymLink() || target.isJunction())
            return {{"ok", false}, {"error", QStringLiteral("输出必须是目标目录中的新文件，不会覆盖既有文件。")}};
        prepared->options.insert("destination", target.absoluteFilePath());
    }
    const int maximumDimension = options.value(QStringLiteral("maximumDimension"), 0).toInt();
    const int cropWidth = options.value(QStringLiteral("cropWidth"), 0).toInt();
    const int cropHeight = options.value(QStringLiteral("cropHeight"), 0).toInt();
    const int orientation = options.value(QStringLiteral("orientation"), 0).toInt();
    if (maximumDimension < 0 || maximumDimension > 8192 || cropWidth < 0 || cropWidth > 8192
        || cropHeight < 0 || cropHeight > 8192 || !QList<int>{0, 90, 180, 270}.contains(orientation))
        return {{"ok", false}, {"error", QStringLiteral("尺寸、裁切或方向参数超出 0–8192／0–270° 范围。")}};
    prepared->requiresConfirmation = operation == "convert" && (maximumDimension > 0 || cropWidth > 0 || cropHeight > 0
        || orientation != 0 || options.value(QStringLiteral("videoBitrate")).toInt() > 0);
    prepared->items = rows; m_plan = std::move(prepared); m_rows = rows; m_prepared = true;
    m_acknowledged = !m_plan->requiresConfirmation; m_status = "prepared"; m_progress = 0;
    m_message = m_plan->requiresConfirmation ? QStringLiteral("输出会改变尺寸、画幅、方向或压缩质量；请先确认质量影响。")
        : QStringLiteral("媒体处理范围已核验，可开始逐项处理。");
    emit changed();
    return {{"ok", true}, {"requiresConfirmation", m_plan->requiresConfirmation}, {"rows", rows}, {"message", m_message}};
}

void MediaProcessingController::setAcknowledged(bool value)
{
    if (m_acknowledged == value) return;
    m_acknowledged = value; emit changed();
}

bool MediaProcessingController::start()
{
    if (!m_plan || busy() || !m_acknowledged) {
        m_message = !m_plan ? QStringLiteral("请先准备媒体处理范围。") : QStringLiteral("请先查看并确认质量影响。");
        emit changed(); return false;
    }
    const QFileInfo executable(m_ffmpeg);
    if (!executable.isFile() || executable.isSymLink() || executable.isJunction()) {
        m_status = "failed"; m_message = QStringLiteral("本机没有经过配置的 FFmpeg 媒体处理工作进程。"); emit changed(); return false;
    }
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_outcome = std::make_shared<Outcome>();
    const auto plan = m_plan; const auto outcome = m_outcome; const auto cancelled = m_cancelled; const QString ffmpeg = m_ffmpeg;
    m_thread = QThread::create([this, plan, outcome, cancelled, ffmpeg] {
        auto update = [this](int value, const QString& text) { emit progressRequested(value, text); };
        try {
            const auto rows = plan->items;
            for (int index = 0; index < rows.size(); ++index) {
                if (cancelled->load()) { outcome->cancelled = true; break; }
                QVariantMap row = rows.at(index).toMap();
                const QString source = row.value("source").toString();
                QString destination = row.value("destination").toString();
                if (plan->operation != "convert") destination = plan->options.value("destination").toString();
                const QFileInfo target(destination);
                if (destination.isEmpty() || target.exists() || target.isSymLink() || target.isJunction()
                    || target.dir().canonicalPath().isEmpty()) {
                    row.insert("state", "failed"); row.insert("message", QStringLiteral("输出目标已存在或目录不可用。"));
                    outcome->rows.append(row); continue;
                }
                QString sourceDigest, error; qint64 sourceSize = QFileInfo(source).size();
                if (!hashFile(source, sourceSize, &sourceDigest, &error, cancelled.get())) {
                    row.insert("state", cancelled->load() ? "cancelled" : "failed"); row.insert("message", error);
                    outcome->rows.append(row); continue;
                }
                const QString extension = extensionFor(plan->options.value("format").toString(), target.suffix().isEmpty() ? "mp4" : target.suffix());
                const QString staged = uniquePartPath(destination) + QStringLiteral(".") + extension;
                QStringList args = commonArguments();
                if (plan->operation == "convert") {
                    args << "-i" << source << "-map" << "0";
                    QStringList filters;
                    const int maximumDimension = plan->options.value("maximumDimension", 0).toInt();
                    if (maximumDimension > 0) filters << QStringLiteral("scale=if(gt(iw,ih),min(iw,%1),-2):if(gt(iw,ih),-2,min(ih,%1))").arg(maximumDimension);
                    const int cropWidth = plan->options.value("cropWidth", 0).toInt(), cropHeight = plan->options.value("cropHeight", 0).toInt();
                    if (cropWidth > 0 && cropHeight > 0) filters << QStringLiteral("crop=%1:%2:%3:%4").arg(cropWidth).arg(cropHeight)
                        .arg(plan->options.value("cropX", 0).toInt()).arg(plan->options.value("cropY", 0).toInt());
                    const int orientation = plan->options.value("orientation", 0).toInt();
                    if (orientation == 90) filters << "transpose=1"; else if (orientation == 180) filters << "transpose=1,transpose=1"; else if (orientation == 270) filters << "transpose=2";
                    if (!filters.isEmpty()) args << "-vf" << filters.join(',');
                    if (extension == "wav") args << "-map" << "0:a:0" << "-vn" << "-c:a" << "pcm_s16le";
                    else args << "-c:v" << "libopenh264" << "-pix_fmt" << "yuv420p" << "-c:a" << "aac" << "-movflags" << "+faststart";
                    const int bitrate = plan->options.value("videoBitrate", 0).toInt();
                    if (bitrate > 0 && extension != "wav") args << "-b:v" << QString::number(bitrate);
                    args << "-f" << formatFor(extension) << staged;
                } else if (plan->operation == "concat") {
                    const QString listPath = uniquePartPath(QDir(plan->outputDirectory).filePath("concat.txt"));
                    QFile list(listPath);
                    if (!list.open(QIODevice::WriteOnly | QIODevice::NewOnly)) error = QStringLiteral("无法建立拼接清单。");
                    else {
                        for (const auto& item : rows) list.write("file '" + item.toMap().value("source").toString().replace("'", "'\\''").toUtf8() + "'\n");
                        list.close(); args << "-f" << "concat" << "-safe" << "0" << "-i" << listPath << "-c" << "copy" << staged;
                        runFfmpeg(ffmpeg, args, QFileInfo(ffmpeg).absolutePath(), *cancelled, &error);
                    }
                    QFile::remove(listPath);
                    if (!error.isEmpty()) { row.insert("state", cancelled->load() ? "cancelled" : "failed"); row.insert("message", error); outcome->rows.append(row); continue; }
                } else if (plan->operation == "mixAudio") {
                    for (const auto& item : rows) args << "-i" << item.toMap().value("source").toString();
                    QString filter;
                    for (int input = 0; input < rows.size(); ++input) filter += QStringLiteral("[%1:a:0]").arg(input);
                    filter += QStringLiteral("amix=inputs=%1:duration=longest:dropout_transition=0:normalize=0[aout]").arg(rows.size());
                    args << "-filter_complex" << filter
                        << "-map" << "[aout]" << "-c:a" << (extension == "wav" ? "pcm_s16le" : "aac") << "-f" << formatFor(extension) << staged;
                } else {
                    args << "-i" << source << "-i" << row.value("audioPath").toString() << "-map" << "0:v:0" << "-map" << "1:a:0"
                        << "-c:v" << "copy" << "-c:a" << "aac" << "-shortest" << "-f" << formatFor(extension) << staged;
                }
                update(5 + int(85.0 * index / std::max<qsizetype>(1, rows.size())), QStringLiteral("正在处理第 %1/%2 项…").arg(index + 1).arg(rows.size()));
                if (plan->operation != "concat") {
                    if (error.isEmpty() && !runFfmpeg(ffmpeg, args, QFileInfo(ffmpeg).absolutePath(), *cancelled, &error)) { }
                }
                const QFileInfo produced(staged);
                QString outputDigest;
                if (error.isEmpty() && produced.isFile() && produced.size() > 0 && produced.size() <= maximumOutputBytes
                    && hashFile(staged, produced.size(), &outputDigest, &error, cancelled.get())) {
                    QString sourceDigestAfter;
                    if (!hashFile(source, sourceSize, &sourceDigestAfter, &error, cancelled.get()) || sourceDigestAfter != sourceDigest)
                        error = QStringLiteral("源素材在处理期间发生变化；未发布当前项目。");
                    if (error.isEmpty() && plan->operation == "replaceAudio") {
                        QString audioDigestAfter;
                        const QString audio = row.value("audioPath").toString();
                        const qint64 audioSize = QFileInfo(audio).size();
                        if (!hashFile(audio, audioSize, &audioDigestAfter, &error, cancelled.get())) { }
                        const QString audioDigest = [&] {
                            QFile file(audio); if (!file.open(QIODevice::ReadOnly)) return QString{};
                            QCryptographicHash hash(QCryptographicHash::Sha256);
                            while (!file.atEnd()) hash.addData(file.read(1024 * 1024));
                            return QString::fromLatin1(hash.result().toHex());
                        }();
                        if (error.isEmpty() && audioDigestAfter != audioDigest)
                            error = QStringLiteral("替换声音源在处理期间发生变化；未发布当前项目。");
                    }
                    if (error.isEmpty() && !runFfmpeg(ffmpeg, {"-nostdin", "-v", "error", "-xerror", "-i", staged, "-f", "null", "-"},
                            QFileInfo(ffmpeg).absolutePath(), *cancelled, &error)) { }
                    if (error.isEmpty() && (QFileInfo::exists(destination) || !QFile::rename(staged, destination))) error = QStringLiteral("输出目标出现变化，未覆盖既有文件。");
                    if (error.isEmpty()) {
                        const QJsonObject provenance{{"formatVersion", 1}, {"operation", plan->operation}, {"source", source},
                            {"sourceSha256", sourceDigest}, {"sourceFileSize", sourceSize}, {"output", destination},
                            {"outputSha256", outputDigest}, {"outputFileSize", produced.size()}, {"rightsStatus", row.value("rightsStatus", "unknown").toString()}};
                        if (!writeManifest(destination + QStringLiteral(".sceneforge.json"), provenance, &error)) { QFile::remove(destination); }
                    }
                }
                QFile::remove(staged);
                row.insert("state", error.isEmpty() ? "completed" : (cancelled->load() ? "cancelled" : "failed"));
                row.insert("message", error); if (error.isEmpty()) { row.insert("output", destination); row.insert("outputSha256", outputDigest); }
                outcome->rows.append(row); error.clear();
                if (plan->operation != "convert") break;
            }
            if (cancelled->load()) outcome->cancelled = true;
            outcome->report = {{"operation", plan->operation}, {"itemCount", rows.size()}, {"rows", outcome->rows}, {"cancelled", outcome->cancelled}};
        } catch (...) { outcome->error = QStringLiteral("媒体处理任务异常终止，原件及已完成结果保持不变。"); }
    });
    connect(m_thread, &QThread::finished, this, &MediaProcessingController::finish);
    m_status = "processing"; m_progress = 0; m_message = QStringLiteral("正在隔离处理媒体项目…"); emit changed(); m_thread->start(); return true;
}

void MediaProcessingController::cancel()
{
    if (busy()) { m_cancelled->store(true); m_message = QStringLiteral("正在取消媒体处理并清理暂存文件…"); emit changed(); }
}

void MediaProcessingController::reset()
{
    if (busy()) { cancel(); return; }
    m_plan.reset(); m_outcome.reset(); m_rows.clear(); m_report.clear(); m_prepared = false; m_acknowledged = false;
    m_status = "idle"; m_message.clear(); m_progress = 0; emit changed();
}

void MediaProcessingController::finish()
{
    m_thread->deleteLater(); m_thread = nullptr;
    if (m_outcome->cancelled || (m_cancelled && m_cancelled->load())) {
        m_status = "cancelled"; m_message = QStringLiteral("媒体处理已取消；已完成项目保留，未开始和当前项目未发布。 ");
    } else if (!m_outcome->error.isEmpty()) {
        m_status = "failed"; m_message = m_outcome->error;
    } else {
        m_status = "completed"; m_message = QStringLiteral("媒体处理完成；各项目已独立核验并写入来源登记。 "); m_progress = 100;
    }
    m_rows = m_outcome->rows; m_report = m_outcome->report; emit changed();
}

} // namespace sceneforge::media
