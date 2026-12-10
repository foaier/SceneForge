#include "mediaprocessingcontroller.h"
#include "mediaworkerclient.h"
#include "../platform/mediaworkerprocessguard.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSize>
#include <QSet>
#include <QTemporaryDir>
#include <algorithm>
#include <functional>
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
    const std::function<bool()>& cancelled = {})
{
    QFile file(path);
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.isJunction() || info.size() != expectedSize
        || expectedSize <= 0 || expectedSize > maximumOutputBytes || !file.open(QIODevice::ReadOnly))
        return fail(error, QStringLiteral("媒体文件不存在、是链接、大小变化或超出 8 GiB 上限。"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 total = 0;
    while (!file.atEnd()) {
        if (cancelled && cancelled()) return fail(error, QStringLiteral("媒体处理已取消。"));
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

QString formatFor(const QString& extension)
{
    if (extension == "mov") return "mov";
    if (extension == "mkv") return "matroska";
    if (extension == "webm") return "webm";
    if (extension == "wav") return "wav";
    if (extension == "m4a") return "ipod";
    return "mp4";
}

bool isSupportedOutput(const QString& operation, const QString& extension)
{
    if (operation == "convert") return QStringList{"mp4", "mov", "mkv", "webm", "wav"}.contains(extension);
    if (operation == "concat") return QStringList{"mp4", "mov", "mkv", "webm"}.contains(extension);
    if (operation == "mixAudio") return QStringList{"wav", "m4a"}.contains(extension);
    if (operation == "replaceAudio") return QStringList{"mp4", "mov", "mkv"}.contains(extension);
    return false;
}

bool probeVideoDimensions(const QString& ffmpeg, const QString& path, QSize* dimensions, QString* error)
{
    const QString executable = QFileInfo(ffmpeg).dir().filePath(QStringLiteral("ffprobe.exe"));
    const QFileInfo probe(executable);
    if (!probe.isFile() || probe.isSymLink() || probe.isJunction())
        return fail(error, QStringLiteral("本机 FFprobe 属性检查器不可用。"));
    QProcess process;
    process.setWorkingDirectory(probe.absolutePath());
    process.setProcessEnvironment(isolatedMediaWorkerEnvironment(executable));
    platform::MediaWorkerProcessGuard lifetime;
    if (!lifetime.prepare(&process, error)) return false;
    process.start(executable, {"-v", "error", "-protocol_whitelist", "file,pipe", "-select_streams", "v:0",
        "-show_entries", "stream=width,height", "-of", "csv=s=x:p=0", path});
    if (!process.waitForStarted(5000)) return fail(error, QStringLiteral("无法启动媒体属性检查器。"));
    QElapsedTimer elapsed; elapsed.start();
    while (process.state() != QProcess::NotRunning && elapsed.elapsed() < 15000)
        process.waitForFinished(50);
    if (process.state() != QProcess::NotRunning) {
        process.kill(); process.waitForFinished(5000);
        return fail(error, QStringLiteral("媒体属性检查超过 15 秒。"));
    }
    const QByteArray output = process.readAllStandardOutput().trimmed();
    const QRegularExpressionMatch match = QRegularExpression(QStringLiteral("^(\\d+)x(\\d+)$"))
        .match(QString::fromLatin1(output));
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || !match.hasMatch()
        || output.size() > 128)
        return fail(error, QStringLiteral("无法核验输入视频尺寸；请确认所选素材含有有效视频流。"));
    const int width = match.captured(1).toInt(), height = match.captured(2).toInt();
    if (width <= 0 || height <= 0 || width > 32768 || height > 32768)
        return fail(error, QStringLiteral("输入视频尺寸超出安全处理范围。"));
    if (dimensions) *dimensions = QSize(width, height);
    return true;
}

bool probeOutputStreams(const QString& ffmpeg, const QString& path, QJsonArray* streams, QString* error)
{
    const QString executable = QFileInfo(ffmpeg).dir().filePath(QStringLiteral("ffprobe.exe"));
    const QFileInfo probe(executable);
    if (!probe.isFile() || probe.isSymLink() || probe.isJunction())
        return fail(error, QStringLiteral("无法核验已处理媒体的输出属性：FFprobe 不可用。"));
    QProcess process;
    process.setWorkingDirectory(probe.absolutePath());
    process.setProcessEnvironment(isolatedMediaWorkerEnvironment(executable));
    platform::MediaWorkerProcessGuard lifetime;
    if (!lifetime.prepare(&process, error)) return false;
    process.start(executable, {"-v", "error", "-protocol_whitelist", "file,pipe", "-show_entries",
        "stream=codec_type,width,height,avg_frame_rate,channels,sample_rate", "-of", "json", path});
    if (!process.waitForStarted(5000)) return fail(error, QStringLiteral("无法启动输出属性检查器。"));
    QElapsedTimer elapsed; elapsed.start();
    while (process.state() != QProcess::NotRunning && elapsed.elapsed() < 15000) process.waitForFinished(50);
    if (process.state() != QProcess::NotRunning) {
        process.kill(); process.waitForFinished(5000);
        return fail(error, QStringLiteral("输出属性检查超过 15 秒。"));
    }
    const QByteArray output = process.readAllStandardOutput();
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(output, &parseError);
    const auto found = document.object().value("streams").toArray();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || output.size() > 64 * 1024
        || parseError.error != QJsonParseError::NoError || found.isEmpty())
        return fail(error, QStringLiteral("无法读取输出流属性；不会发布未经核验的文件。"));
    if (streams) *streams = found;
    return true;
}

bool frameRateMatches(const QString& actual, const QString& expected)
{
    const auto ratio = [](const QString& value, qint64* numerator, qint64* denominator) {
        static const QRegularExpression pattern(QStringLiteral("^(\\d+)/(\\d+)$"));
        static const QRegularExpression integerPattern(QStringLiteral("^(\\d+)$"));
        const auto match = pattern.match(value);
        if (!match.hasMatch()) {
            const auto integerMatch = integerPattern.match(value);
            if (!integerMatch.hasMatch()) return false;
            *numerator = integerMatch.captured(1).toLongLong(); *denominator = 1;
            return *numerator > 0;
        }
        *numerator = match.captured(1).toLongLong(); *denominator = match.captured(2).toLongLong();
        return *numerator > 0 && *denominator > 0;
    };
    qint64 actualNumerator = 0, actualDenominator = 0, expectedNumerator = 0, expectedDenominator = 0;
    return ratio(actual, &actualNumerator, &actualDenominator) && ratio(expected, &expectedNumerator, &expectedDenominator)
        && actualNumerator * expectedDenominator == expectedNumerator * actualDenominator;
}

bool validateOutputProperties(const QString& operation, const QString& extension, const QVariantMap& options,
    const QJsonArray& streams, QString* error)
{
    QJsonObject video, audio;
    for (const auto& value : streams) {
        const auto stream = value.toObject();
        if (stream.value("codec_type").toString() == "video" && video.isEmpty()) video = stream;
        if (stream.value("codec_type").toString() == "audio" && audio.isEmpty()) audio = stream;
    }
    const bool needsVideo = operation != "mixAudio" && extension != "wav";
    const bool needsAudio = operation == "mixAudio" || extension == "wav";
    if ((needsVideo && video.isEmpty()) || (needsAudio && audio.isEmpty()))
        return fail(error, QStringLiteral("输出缺少所选操作要求的完整画面或声音流。"));
    const int requestedChannels = options.value("channels", 0).toInt();
    if (!audio.isEmpty() && requestedChannels > 0 && audio.value("channels").toInt() != requestedChannels)
        return fail(error, QStringLiteral("实际输出声道数与所选声道不一致。"));
    const QString requestedRate = options.value("frameRate", "source").toString();
    if (!video.isEmpty() && requestedRate != "source" && !frameRateMatches(video.value("avg_frame_rate").toString(), requestedRate))
        return fail(error, QStringLiteral("实际输出帧率与所选帧率不一致。"));
    if (!video.isEmpty() && operation == "convert") {
        const int width = video.value("width").toInt(), height = video.value("height").toInt();
        const int maximumDimension = options.value("maximumDimension", 0).toInt();
        if (width <= 0 || height <= 0 || (maximumDimension > 0 && std::max(width, height) > maximumDimension))
            return fail(error, QStringLiteral("实际输出尺寸不符合所选尺寸范围。"));
        const int cropWidth = options.value("cropWidth", 0).toInt(), cropHeight = options.value("cropHeight", 0).toInt();
        if (cropWidth > 0 && maximumDimension == 0) {
            const int orientation = options.value("orientation", 0).toInt();
            const bool rotated = orientation == 90 || orientation == 270;
            if (width != (rotated ? cropHeight : cropWidth) || height != (rotated ? cropWidth : cropHeight))
                return fail(error, QStringLiteral("实际输出裁切尺寸与预览设置不一致。"));
        }
    }
    return true;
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

bool runFfmpeg(const QString& executable, const QStringList& arguments, const QString& workingDirectory,
    const std::function<bool()>& cancelled, QString* error)
{
    QProcess process;
    process.setWorkingDirectory(workingDirectory);
    process.setProcessEnvironment(isolatedMediaWorkerEnvironment(executable));
    platform::MediaWorkerProcessGuard lifetime;
    if (!lifetime.prepare(&process, error)) return false;
    process.start(executable, arguments);
    if (!process.waitForStarted(5000)) return fail(error, QStringLiteral("无法启动媒体处理工作进程。"));
    QElapsedTimer elapsed; elapsed.start();
    while (process.state() != QProcess::NotRunning) {
        if (cancelled() || elapsed.elapsed() > 12LL * 60 * 60 * 1000) {
            process.kill();
            process.waitForFinished(5000);
            return fail(error, cancelled() ? QStringLiteral("媒体处理已取消，当前项目没有发布部分输出。")
                : QStringLiteral("媒体处理超过 12 小时限制；当前项目没有发布部分输出。"));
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
        QStringLiteral("-xerror"), QStringLiteral("-y"), QStringLiteral("-threads"), QStringLiteral("2")};
}

void appendLocalInput(QStringList* arguments, const QString& path, bool concat = false)
{
    arguments->append({QStringLiteral("-protocol_whitelist"), concat ? QStringLiteral("file,pipe,concat,subfile")
        : QStringLiteral("file,pipe,subfile"), QStringLiteral("-i"), path});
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
        m_ffmpeg = fromEnvironment.isEmpty()
            ? QDir(QCoreApplication::applicationDirPath()).filePath("media-processing/ffmpeg.exe") : fromEnvironment;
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

QString MediaProcessingController::localPath(const QVariant& value) const
{
    const QUrl url = value.toUrl();
    if (url.isLocalFile()) return url.toLocalFile();
    const QString path = value.toString();
    return QFileInfo(path).isAbsolute() ? path : QString{};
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
    if ((operation == "concat" || operation == "mixAudio") && sources.size() < 2)
        return {{"ok", false}, {"error", QStringLiteral("拼接或合声至少需要两个输入项目。")}};
    if (operation == "replaceAudio" && sources.size() != 1)
        return {{"ok", false}, {"error", QStringLiteral("替换音轨一次只处理一条视频。")}};
    const QString requestedDirectory = options.value(QStringLiteral("outputDirectory")).toString();
    if (requestedDirectory.isEmpty())
        return {{"ok", false}, {"error", QStringLiteral("请选择输出目录。")}};
    const QString directory = QFileInfo(requestedDirectory).absoluteFilePath();
    const QFileInfo outputDir(directory);
    if (directory.isEmpty() || !outputDir.isDir() || outputDir.isSymLink() || outputDir.isJunction()
        || directory.compare(outputDir.canonicalFilePath(), Qt::CaseInsensitive) != 0)
        return {{"ok", false}, {"error", QStringLiteral("输出目录必须是已存在的本机普通目录。")}};
    if (operation == "convert" && options.value(QStringLiteral("format")).toString().isEmpty())
        return {{"ok", false}, {"error", QStringLiteral("格式转换需要明确输出格式。")}};
    const QString conversionFormat = options.value(QStringLiteral("format")).toString().trimmed().toLower();
    if (operation == "convert" && !isSupportedOutput(operation, conversionFormat))
        return {{"ok", false}, {"error", QStringLiteral("转换格式不受支持；请选择 MP4、MOV、MKV、WebM 或 WAV。")} };
    auto prepared = std::make_shared<Prepared>();
    prepared->operation = operation; prepared->options = options; prepared->outputDirectory = directory;
    if (operation == "convert") prepared->options.insert("format", conversionFormat);
    QVariantList rows; QSet<QString> destinations;
    for (int index = 0; index < sources.size(); ++index) {
        const QVariantMap source = sources.at(index).toMap();
        const QString path = source.value(QStringLiteral("path")).toString();
        qint64 size = 0;
        if (!validateSource(path, &size, &error)) return {{"ok", false}, {"error", error}};
        QVariantMap row{{"index", index}, {"source", path}, {"sourceBytes", size}, {"state", QStringLiteral("pending")}};
        row.insert("rightsStatus", source.value(QStringLiteral("rightsStatus"), QStringLiteral("unknown")).toString());
        if (operation == "convert") {
            QString destination = source.value(QStringLiteral("destination")).toString();
            if (destination.isEmpty()) destination = QDir(directory).filePath(QFileInfo(path).completeBaseName()
                + QStringLiteral("-converted.") + conversionFormat);
            if (QFileInfo(destination).dir().canonicalPath().compare(directory, Qt::CaseInsensitive) != 0)
                return {{"ok", false}, {"error", QStringLiteral("批量转换输出必须位于所选输出目录。")}};
            const QFileInfo target(destination);
            const QString normalized = QDir::cleanPath(target.absoluteFilePath()).toCaseFolded();
            if (target.exists() || target.isSymLink() || target.isJunction()
                || QFileInfo::exists(destination + QStringLiteral(".sceneforge.json"))
                || destinations.contains(normalized))
                return {{"ok", false}, {"error", QStringLiteral("计划中的输出文件或来源登记已存在，或批量目标发生重名；不会覆盖。")}};
            destinations.insert(normalized); row.insert("destination", target.absoluteFilePath());
        }
        if (operation == "replaceAudio") {
            const QString audio = source.value(QStringLiteral("audioPath")).toString();
            if (!validateSource(audio, nullptr, &error)) return {{"ok", false}, {"error", error}};
            row.insert("audioPath", audio);
            row.insert("audioRightsStatus", source.value(QStringLiteral("audioRightsStatus"), QStringLiteral("unknown")).toString());
        }
        rows.append(row);
    }
    if (operation != "convert") {
        const QString requested = options.value(QStringLiteral("destination")).toString();
        if (requested.isEmpty()) return {{"ok", false}, {"error", QStringLiteral("该操作需要明确输出文件。")}};
        const QFileInfo target(requested);
        if (!target.isAbsolute() || target.dir().canonicalPath().isEmpty() || target.exists()
            || target.isSymLink() || target.isJunction()
            || QFileInfo::exists(target.absoluteFilePath() + QStringLiteral(".sceneforge.json")))
            return {{"ok", false}, {"error", QStringLiteral("输出必须是目标目录中的新文件，不会覆盖既有文件。")}};
        if (target.dir().canonicalPath().compare(outputDir.canonicalFilePath(), Qt::CaseInsensitive) != 0)
            return {{"ok", false}, {"error", QStringLiteral("输出文件必须位于所选输出目录。")}};
        const QString extension = target.suffix().toLower();
        if (!isSupportedOutput(operation, extension))
            return {{"ok", false}, {"error", QStringLiteral("所选操作不支持该输出格式；请选择界面列出的容器。")} };
        if (!options.value(QStringLiteral("format")).toString().isEmpty()
            && options.value(QStringLiteral("format")).toString().compare(extension, Qt::CaseInsensitive) != 0)
            return {{"ok", false}, {"error", QStringLiteral("输出文件扩展名与选定格式不一致。")} };
        prepared->options.insert("destination", target.absoluteFilePath());
        prepared->options.insert("format", extension);
    }
    const int maximumDimension = options.value(QStringLiteral("maximumDimension"), 0).toInt();
    const int cropWidth = options.value(QStringLiteral("cropWidth"), 0).toInt();
    const int cropHeight = options.value(QStringLiteral("cropHeight"), 0).toInt();
    const int orientation = options.value(QStringLiteral("orientation"), 0).toInt();
    const int cropX = options.value(QStringLiteral("cropX"), 0).toInt();
    const int cropY = options.value(QStringLiteral("cropY"), 0).toInt();
    if (maximumDimension < 0 || maximumDimension == 1 || maximumDimension > 8192 || cropWidth < 0 || cropWidth == 1 || cropWidth > 8192
        || cropHeight < 0 || cropHeight == 1 || cropHeight > 8192 || cropX < 0 || cropX > 8192 || cropY < 0 || cropY > 8192
        || ((cropWidth == 0) != (cropHeight == 0)) || !QList<int>{0, 90, 180, 270}.contains(orientation))
        return {{"ok", false}, {"error", QStringLiteral("尺寸、裁切或方向参数超出 0–8192／0–270° 范围。")}};
    if (cropWidth == 0 && (cropX != 0 || cropY != 0))
        return {{"ok", false}, {"error", QStringLiteral("未设置裁切尺寸时，裁切位置必须为 0。")} };
    if (operation == "convert" && cropWidth > 0) {
        if (cropWidth % 2 != 0 || cropHeight % 2 != 0)
            return {{"ok", false}, {"error", QStringLiteral("当前视频输出使用 YUV420；裁切宽高必须为偶数像素。")}};
        for (const auto& rowValue : rows) {
            const QVariantMap row = rowValue.toMap(); QSize dimensions;
            if (!probeVideoDimensions(m_ffmpeg, row.value("source").toString(), &dimensions, &error))
                return {{"ok", false}, {"error", error}};
            if (cropX + cropWidth > dimensions.width() || cropY + cropHeight > dimensions.height())
                return {{"ok", false}, {"error", QStringLiteral("裁切矩形超出第 %1 项原始画面范围 %2×%3。").arg(row.value("index").toInt() + 1).arg(dimensions.width()).arg(dimensions.height())}};
        }
    }
    const int bitrate = options.value(QStringLiteral("videoBitrate"), 0).toInt();
    if (bitrate < 0 || bitrate > 100000000)
        return {{"ok", false}, {"error", QStringLiteral("视频码率必须为 0–100000000 bit/s。")} };
    const QString rate = options.value("frameRate", "source").toString();
    if (!QStringList{"source", "24000/1001", "24", "25", "30000/1001", "30", "50", "60000/1001", "60"}.contains(rate)
        || !QList<int>{0, 1, 2}.contains(options.value("channels", 0).toInt()))
        return {{"ok", false}, {"error", QStringLiteral("请选择列出的帧率和原声道／单声道／双声道输出。")}};
    prepared->requiresConfirmation = true;
    prepared->items = rows; m_plan = std::move(prepared); m_rows = rows; m_prepared = true;
    m_acknowledged = !m_plan->requiresConfirmation; m_status = "prepared"; m_progress = 0;
    m_message = m_plan->requiresConfirmation ? QStringLiteral("请检查输出规格、质量影响与来源授权登记后确认。")
        : QStringLiteral("媒体处理范围已核验，可开始逐项处理。");
    emit changed();
    return {{"ok", true}, {"requiresConfirmation", m_plan->requiresConfirmation}, {"rows", rows}, {"message", m_message}};
}

void MediaProcessingController::setAcknowledged(bool value)
{
    if (m_acknowledged == value) return;
    m_acknowledged = value;
    if (m_plan) {
        for (auto& item : m_plan->items) {
            QVariantMap row = item.toMap();
            if (row.value("rightsStatus").toString().isEmpty() || row.value("rightsStatus").toString() == "unknown")
                row.insert("rightsStatus", value ? "reviewed-by-user" : "unknown");
            if (row.contains("audioPath") && (row.value("audioRightsStatus").toString().isEmpty() || row.value("audioRightsStatus").toString() == "unknown"))
                row.insert("audioRightsStatus", value ? "reviewed-by-user" : "unknown");
            item = row;
        }
        m_rows = m_plan->items;
    }
    emit changed();
}

bool MediaProcessingController::start()
{
    if (!m_plan || !m_prepared || busy() || !m_acknowledged) {
        m_message = !m_plan ? QStringLiteral("请先准备媒体处理范围。") : QStringLiteral("请先查看并确认质量影响。");
        emit changed(); return false;
    }
    const QFileInfo executable(m_ffmpeg);
    if (!executable.isFile() || executable.isSymLink() || executable.isJunction()) {
        m_status = "failed"; m_message = QStringLiteral("本机没有经过配置的 FFmpeg 媒体处理工作进程。"); emit changed(); return false;
    }
    m_cancelled = std::make_shared<std::atomic_bool>(false); m_outcome = std::make_shared<Outcome>();
    m_itemCancellations.clear();
    for (qsizetype i = 0; i < m_plan->items.size(); ++i) m_itemCancellations.append(std::make_shared<std::atomic_bool>(false));
    const auto itemCancellations = m_itemCancellations;
    const auto plan = m_plan; const auto outcome = m_outcome; const auto cancelled = m_cancelled; const QString ffmpeg = m_ffmpeg;
    m_thread = QThread::create([this, plan, outcome, cancelled, ffmpeg, itemCancellations] {
        auto update = [this](int value, const QString& text) { emit progressRequested(value, text); };
        try {
            const auto rows = plan->items;
            for (int index = 0; index < rows.size(); ++index) {
                QVariantMap row = rows.at(index).toMap();
                if (row.value("state").toString() == QStringLiteral("completed")) { outcome->rows.append(row); continue; }
                if (cancelled->load()) { outcome->cancelled = true; break; }
                const auto itemCancelled = [cancelled, item = itemCancellations.at(index)] { return cancelled->load() || item->load(); };
                const QString source = row.value("source").toString();
                QString destination = row.value("destination").toString();
                if (plan->operation != "convert") destination = plan->options.value("destination").toString();
                const QFileInfo target(destination);
                if (destination.isEmpty() || target.exists() || target.isSymLink() || target.isJunction()
                    || target.dir().canonicalPath().compare(plan->outputDirectory, Qt::CaseInsensitive) != 0) {
                    row.insert("state", QStringLiteral("failed")); row.insert("message", QStringLiteral("输出目标已存在或目录不可用。"));
                    outcome->rows.append(row); if (plan->operation != "convert") break; continue;
                }
                QString error; QVariantList sourceRecords;
                QVariantList sourcePaths;
                if (plan->operation == "convert") sourcePaths.append(row);
                else for (const auto& input : rows) sourcePaths.append(input);
                if (plan->operation == "replaceAudio")
                    sourcePaths.append(QVariantMap{{"source", row.value("audioPath")}, {"rightsStatus", row.value("audioRightsStatus", "unknown")}});
                QString sourceDigest; qint64 sourceSize = 0;
                for (const auto& input : sourcePaths) {
                    const QVariantMap sourceRow = input.toMap();
                    const QString inputPath = sourceRow.value("source").toString();
                    const qint64 inputSize = QFileInfo(inputPath).size(); QString inputDigest;
                    if (!hashFile(inputPath, inputSize, &inputDigest, &error, itemCancelled)) break;
                    sourceRecords.append(QVariantMap{{"path", inputPath}, {"sha256", inputDigest}, {"fileSize", inputSize},
                        {"rightsStatus", sourceRow.value("rightsStatus", "unknown").toString()}});
                    if (sourceDigest.isEmpty()) { sourceDigest = inputDigest; sourceSize = inputSize; }
                }
                if (!error.isEmpty()) {
                    row.insert("state", itemCancelled() ? QStringLiteral("cancelled") : QStringLiteral("failed")); row.insert("message", error);
                    outcome->rows.append(row); if (cancelled->load() || plan->operation != "convert") break; continue;
                }
                const QString extension = plan->options.value("format").toString();
                QTemporaryDir staging(QDir(plan->outputDirectory).filePath(QStringLiteral(".sceneforge-media-XXXXXX")));
                if (!staging.isValid()) {
                    row.insert("state", QStringLiteral("failed")); row.insert("message", QStringLiteral("无法建立独占暂存目录。"));
                    outcome->rows.append(row); if (plan->operation != "convert") break; continue;
                }
                const QString staged = QDir(staging.path()).filePath(QStringLiteral("output.") + extension);
                QStringList args = commonArguments();
                if (plan->operation == "convert") {
                    appendLocalInput(&args, source);
                    if (extension == "wav") args << "-map" << "0:a:0";
                    else args << "-map" << "0:v:0" << "-map" << "0:a:0?";
                    QStringList filters;
                    const int maximumDimension = plan->options.value("maximumDimension", 0).toInt();
                    if (extension != "wav") {
                        const int cropWidth = plan->options.value("cropWidth", 0).toInt(), cropHeight = plan->options.value("cropHeight", 0).toInt();
                        if (cropWidth > 0) filters << QStringLiteral("crop=%1:%2:%3:%4").arg(cropWidth).arg(cropHeight)
                            .arg(plan->options.value("cropX", 0).toInt()).arg(plan->options.value("cropY", 0).toInt());
                        const int orientation = plan->options.value("orientation", 0).toInt();
                        if (orientation == 90) filters << "transpose=1"; else if (orientation == 180) filters << "transpose=1,transpose=1"; else if (orientation == 270) filters << "transpose=2";
                        if (maximumDimension > 0) filters << QStringLiteral("scale=w='min(iw,%1)':h='min(ih,%1)':force_original_aspect_ratio=decrease:force_divisible_by=2").arg(maximumDimension);
                        else filters << "scale=trunc(iw/2)*2:trunc(ih/2)*2";
                        const QString rate = plan->options.value("frameRate", "source").toString();
                        if (rate != "source") filters << QStringLiteral("fps=%1").arg(rate);
                    }
                    if (!filters.isEmpty()) args << "-vf" << filters.join(',');
        if (extension == "wav") args << "-vn" << "-c:a" << "pcm_s16le";
                    else if (extension == "webm") args << "-c:v" << "libvpx-vp9" << "-pix_fmt" << "yuv420p" << "-c:a" << "libopus";
                    else args << "-c:v" << "libopenh264" << "-pix_fmt" << "yuv420p" << "-c:a" << "aac";
                    const int bitrate = plan->options.value("videoBitrate", 0).toInt();
                    if (bitrate > 0 && extension != "wav") args << "-b:v" << QString::number(bitrate);
                    const int channels = plan->options.value("channels", 0).toInt();
                    if (channels > 0) args << "-ac" << QString::number(channels);
                    if ((extension == "mp4" || extension == "mov") && extension != "wav") args << "-movflags" << "+faststart";
                    args << "-f" << formatFor(extension) << staged;
                } else if (plan->operation == "concat") {
                    const QString listPath = QDir(staging.path()).filePath("concat.txt");
                    QFile list(listPath);
                    if (!list.open(QIODevice::WriteOnly | QIODevice::NewOnly)) error = QStringLiteral("无法建立拼接清单。");
                    else {
                        for (const auto& item : rows) {
                            QString path = item.toMap().value("source").toString();
                            if (path.contains('\n') || path.contains('\r')) { error = QStringLiteral("拼接来源路径不能包含换行符。"); break; }
                            QString validationError;
                            const QStringList validationArgs = {QStringLiteral("-nostdin"), QStringLiteral("-hide_banner"),
                                QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-xerror"),
                                QStringLiteral("-protocol_whitelist"), QStringLiteral("file,pipe,subfile"),
                                QStringLiteral("-i"), path, QStringLiteral("-map"), QStringLiteral("0:v:0"),
                                QStringLiteral("-map"), QStringLiteral("0:a?"), QStringLiteral("-f"), QStringLiteral("null"),
                                QStringLiteral("-")};
                            if (!runFfmpeg(ffmpeg, validationArgs, QFileInfo(ffmpeg).absolutePath(), itemCancelled, &validationError)) {
                                error = QStringLiteral("拼接输入无法完整解码（%1）：%2")
                                    .arg(QFileInfo(path).fileName(), validationError);
                                break;
                            }
                            list.write("file '" + path.replace("'", "'\\''").toUtf8() + "'\n");
                        }
                        list.close(); args << "-f" << "concat" << "-safe" << "0";
                        if (error.isEmpty()) {
                            appendLocalInput(&args, listPath, true); args << "-c" << "copy" << "-f" << formatFor(extension) << staged;
                            runFfmpeg(ffmpeg, args, QFileInfo(ffmpeg).absolutePath(), itemCancelled, &error);
                        }
                    }
                } else if (plan->operation == "mixAudio") {
                    for (const auto& item : rows) appendLocalInput(&args, item.toMap().value("source").toString());
                    QString filter;
                    for (int input = 0; input < rows.size(); ++input) filter += QStringLiteral("[%1:a:0]").arg(input);
                    filter += QStringLiteral("amix=inputs=%1:duration=longest:dropout_transition=0:normalize=0[aout]").arg(rows.size());
                    args << "-filter_complex" << filter
                        << "-map" << "[aout]" << "-c:a" << (extension == "wav" ? "pcm_s16le" : "aac") << "-f" << formatFor(extension) << staged;
                } else {
                    appendLocalInput(&args, source); appendLocalInput(&args, row.value("audioPath").toString());
                    args << "-map" << "0:v:0" << "-map" << "1:a:0"
                        << "-c:v" << "copy" << "-c:a" << "aac" << "-af" << "apad" << "-shortest" << "-f" << formatFor(extension) << staged;
                }
                update(5 + int(85.0 * index / std::max<qsizetype>(1, rows.size())), QStringLiteral("正在处理第 %1/%2 项…").arg(index + 1).arg(rows.size()));
                if (plan->operation != "concat") {
                    if (error.isEmpty() && !runFfmpeg(ffmpeg, args, QFileInfo(ffmpeg).absolutePath(), itemCancelled, &error)) { }
                }
                const QFileInfo produced(staged);
                QString outputDigest;
                if (error.isEmpty() && (!produced.isFile() || produced.size() <= 0 || produced.size() > maximumOutputBytes))
                    error = QStringLiteral("处理没有生成有效输出，或输出超过 8 GiB 上限。");
                if (error.isEmpty() && !hashFile(staged, produced.size(), &outputDigest, &error, itemCancelled)) { }
                if (error.isEmpty()) {
                    for (const auto& recordValue : sourceRecords) {
                        const auto record = recordValue.toMap(); QString sourceAfter;
                        if (!hashFile(record.value("path").toString(), record.value("fileSize").toLongLong(),
                                &sourceAfter, &error, itemCancelled) || sourceAfter != record.value("sha256").toString()) {
                            error = QStringLiteral("源素材在处理期间发生变化；未发布当前项目。"); break;
                        }
                    }
                    if (error.isEmpty() && !runFfmpeg(ffmpeg, {"-nostdin", "-v", "error", "-xerror",
                            "-protocol_whitelist", "file,pipe", "-i", staged, "-f", "null", "-"},
                            QFileInfo(ffmpeg).absolutePath(), itemCancelled, &error)) { }
                    QJsonArray outputStreams;
                    if (error.isEmpty() && (!probeOutputStreams(ffmpeg, staged, &outputStreams, &error)
                        || !validateOutputProperties(plan->operation, extension, plan->options, outputStreams, &error))) { }
                    if (error.isEmpty() && itemCancelled()) error = QStringLiteral("媒体处理已取消；未发布当前项目。");
                    if (error.isEmpty() && (QFileInfo::exists(destination)
                        || QFileInfo(destination).dir().canonicalPath().compare(plan->outputDirectory, Qt::CaseInsensitive) != 0
                        || !QFile::rename(staged, destination))) error = QStringLiteral("输出目标出现变化，未覆盖既有文件。");
                    if (error.isEmpty()) {
                        const QJsonObject provenance{{"formatVersion", 1}, {"operation", plan->operation}, {"options", QJsonObject::fromVariantMap(plan->options)}, {"source", source},
                            {"sources", QJsonArray::fromVariantList(sourceRecords)}, {"sourceSha256", sourceDigest}, {"sourceFileSize", sourceSize}, {"output", destination},
                            {"outputSha256", outputDigest}, {"outputFileSize", produced.size()}, {"outputStreams", outputStreams},
                            {"rightsStatus", row.value("rightsStatus", "unknown").toString()}};
                        if (!writeManifest(destination + QStringLiteral(".sceneforge.json"), provenance, &error)) { QFile::remove(destination); }
                    }
                }
                row.insert("state", error.isEmpty() ? QStringLiteral("completed")
                    : (itemCancelled() ? QStringLiteral("cancelled") : QStringLiteral("failed")));
                row.insert("message", error); if (error.isEmpty()) { row.insert("output", destination); row.insert("outputSha256", outputDigest); }
                outcome->rows.append(row); error.clear();
                if (plan->operation != "convert") break;
            }
            QSet<int> seen;
            for (const auto& item : outcome->rows) seen.insert(item.toMap().value("index").toInt());
            if (cancelled->load()) {
                for (int index = 0; index < rows.size(); ++index) {
                    QVariantMap row = rows.at(index).toMap();
                    if (seen.contains(row.value("index").toInt())) continue;
                    if (row.value("state") == "completed") { outcome->rows.append(row); continue; }
                    row.insert("state", QStringLiteral("not_started"));
                    row.insert("message", QStringLiteral("取消时尚未开始；未创建输出。")); outcome->rows.append(row);
                }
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

void MediaProcessingController::cancelItem(int index)
{
    if (!busy() || !m_plan) return;
    if (m_plan->operation != "convert") { cancel(); return; }
    for (qsizetype i = 0; i < m_plan->items.size(); ++i)
        if (m_plan->items.at(i).toMap().value("index").toInt() == index) m_itemCancellations.at(i)->store(true);
}

bool MediaProcessingController::retryIncomplete()
{
    if (busy() || !m_plan || m_prepared || m_status == "completed") return false;
    QVariantList retryItems;
    m_previousRows.clear();
    for (const auto& item : m_rows) {
        const QVariantMap row = item.toMap();
        const QString output = row.value("output").toString();
        if (!output.isEmpty() && QFileInfo::exists(output)
            && QFileInfo::exists(output + QStringLiteral(".sceneforge.json")))
            m_previousRows.append(row);
        else
            retryItems.append(row);
    }
    if (retryItems.isEmpty()) return false;
    m_plan->items = std::move(retryItems);
    m_retrying = true;
    m_prepared = true; m_acknowledged = false; m_status = "prepared";
    m_message = QStringLiteral("已完成结果保留；请核对未完成项的来源与输出条件，确认后重试。");
    emit changed(); return true;
}

void MediaProcessingController::reset()
{
    if (busy()) { cancel(); return; }
    m_plan.reset(); m_outcome.reset(); m_rows.clear(); m_previousRows.clear(); m_completedItemIndexes.clear(); m_report.clear(); m_prepared = false; m_acknowledged = false; m_retrying = false;
    m_status = "idle"; m_message.clear(); m_progress = 0; emit changed();
}

void MediaProcessingController::finish()
{
    m_thread->deleteLater(); m_thread = nullptr;
    m_prepared = false;
    QSet<int> failedItemIndexes;
    bool hasCancelledItem = false;
    for (const auto& item : m_outcome->rows)
        if (item.toMap().value("state").toString() == QStringLiteral("cancelled"))
            hasCancelledItem = true;
        else if (item.toMap().value("state").toString() != QStringLiteral("completed"))
            failedItemIndexes.insert(item.toMap().value("index").toInt());
    if (!m_previousRows.isEmpty()) {
        QVariantList merged = m_previousRows;
        for (const auto& item : m_outcome->rows) merged.append(item);
        std::sort(merged.begin(), merged.end(), [](const QVariant& left, const QVariant& right) {
            return left.toMap().value("index").toInt() < right.toMap().value("index").toInt();
        });
        m_outcome->rows = merged;
        m_outcome->report.insert("itemCount", merged.size());
        m_outcome->report.insert("rows", merged);
        m_previousRows.clear();
    }
    m_completedItemIndexes.clear();
    for (const auto& item : m_outcome->rows) {
        const QVariantMap row = item.toMap();
        if (row.value("state").toString() == QStringLiteral("completed"))
            m_completedItemIndexes.insert(row.value("index").toInt());
    }
    const int completed = m_completedItemIndexes.size();
    if (m_retrying && !m_outcome->cancelled && !hasCancelledItem && failedItemIndexes.isEmpty()) {
        m_status = "completed"; m_message = QStringLiteral("媒体处理完成；重试后所有项目均已核验并登记来源。"); m_progress = 100;
    } else if (m_outcome->cancelled || (m_cancelled && m_cancelled->load())) {
        m_status = "cancelled"; m_message = QStringLiteral("媒体处理已取消；已发布 %1 项保留，其余项可重新核对后重试。").arg(completed);
    } else if (hasCancelledItem) {
        m_status = completed > 0 ? "partial" : "cancelled";
        m_message = QStringLiteral("%1 项已取消，已完成 %2 项；其他项目保持独立状态，可重新检查未完成项。").arg(
            std::count_if(m_outcome->rows.cbegin(), m_outcome->rows.cend(), [](const QVariant& item) {
                return item.toMap().value("state").toString() == QStringLiteral("cancelled");
            })).arg(completed);
    } else if (!m_outcome->error.isEmpty()) {
        m_status = "failed"; m_message = m_outcome->error;
    } else if (completed != m_outcome->rows.size()) {
        m_status = completed > 0 ? "partial" : "failed";
        m_message = QStringLiteral("已完成 %1 项，未完成 %2 项；请查看逐项原因，已完成结果保留。").arg(completed).arg(m_outcome->rows.size() - completed);
    } else {
        m_status = "completed"; m_message = QStringLiteral("媒体处理完成；各项目已独立核验并写入来源登记。 "); m_progress = 100;
    }
    m_retrying = false;
    m_rows = m_outcome->rows; m_report = m_outcome->report; emit changed();
}

} // namespace sceneforge::media
