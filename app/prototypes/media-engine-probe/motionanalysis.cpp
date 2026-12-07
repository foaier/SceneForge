#include "motionanalysis.h"
#include "probechecks.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/tracking.hpp>

#include <cmath>
#include <limits>

namespace sceneforge::probe {
namespace {

constexpr int Width = 320;
constexpr int Height = 180;
constexpr int Frames = 31;

QByteArray fileHash(const QString &path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly) && file.size() > 0 && file.size() <= 16 * 1024 * 1024,
            "analysis source missing or exceeds prototype limit");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(hash.addData(&file), "analysis source could not be hashed");
    return hash.result().toHex();
}

std::unique_ptr<Mlt::Producer> openSource(Mlt::Profile &settings, const QString &path)
{
    auto producer = std::make_unique<Mlt::Producer>(settings, "avformat", path.toUtf8().constData());
    require(producer->is_valid() && producer->get_length() == Frames, "analysis media unavailable");
    producer->set("audio_index", -1);
    return producer;
}

cv::Mat picture(Mlt::Producer &source, int position)
{
    auto frame = frameAt(source, position);
    int width = Width;
    int height = Height;
    auto format = mlt_image_rgba;
    uint8_t *data = frame->get_image(format, width, height);
    require(data && format == mlt_image_rgba && width == Width && height == Height,
            "analysis requires the expected full-size RGBA frame");
    cv::Mat bgr;
    cv::cvtColor(cv::Mat(height, width, CV_8UC4, data), bgr, cv::COLOR_RGBA2BGR);
    return bgr;
}

cv::Mat gray(const cv::Mat &frame)
{
    cv::Mat result;
    cv::cvtColor(frame, result, cv::COLOR_BGR2GRAY);
    result.convertTo(result, CV_64F);
    return result;
}

double number(const QJsonObject &object, const char *key, double limit)
{
    const QJsonValue value = object.value(QLatin1String(key));
    const double result = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    require(value.isDouble() && std::isfinite(result) && std::abs(result) <= limit,
            "invalid analysis number: " + std::string(key));
    return result;
}

QJsonArray readSamples(const QString &path, const QByteArray &digest, const QString &kind,
                       const QString &sourceName)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly) && file.size() > 0 && file.size() <= 1024 * 1024,
            "analysis missing or too large");
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    require(error.error == QJsonParseError::NoError && document.isObject(), "invalid analysis JSON");
    const QJsonObject object = document.object();
    require(object.value("schema").toInt() == 1 && object.value("kind").toString() == kind
                && object.value("source").toString() == sourceName
                && object.value("opencv").toString() == QLatin1String(CV_VERSION)
                && object.value("algorithm").toString() == (kind == "tracking"
                    ? "TrackerKCF" : "phaseCorrelate:first-frame:translation")
                && object.value("sha256").toString().toLatin1() == digest
                && object.value("width").toInt() == Width && object.value("height").toInt() == Height
                && object.value("rate").toString() == "25/1", "stale or incompatible motion analysis");
    const QJsonArray samples = object.value("samples").toArray();
    require(samples.size() == Frames, "incomplete motion analysis");
    for (int frame = 0; frame < Frames; ++frame) {
        const QJsonObject sample = samples.at(frame).toObject();
        require(number(sample, "frame", Frames) == frame && sample.value("valid").isBool(),
                "motion sample identity/validity mismatch");
        const double x = number(sample, "x", kind == "tracking" ? Width : 16);
        const double y = number(sample, "y", kind == "tracking" ? Height : 16);
        if (kind == "tracking") {
            const double w = number(sample, "w", Width);
            const double h = number(sample, "h", Height);
            // 当前 KCF 原型只验证固定大小目标，拒绝把未支持的缩放当作已应用。
            require(w == 48 && h == 40 && (!sample.value("valid").toBool()
                        || (x >= 0 && y >= 0 && x + w <= Width && y + h <= Height)),
                    "invalid or unsupported target rectangle");
        }
    }
    return samples;
}

} // 匿名命名空间

void analyzeMotion(Mlt::Profile &settings, const QString &directory, const QString &kind,
                   const QString &destination)
{
    cv::setNumThreads(1);
    const bool stabilization = kind == "stabilize";
    require(stabilization || kind == "tracking" || kind == "tracking-lost", "unknown analysis kind");
    const QString sourceName = stabilization ? "shake.mkv" : kind == "tracking-lost" ? "lost.mkv" : "target.mkv";
    const QString path = QDir(directory).filePath(sourceName);
    const QByteArray before = fileHash(path);
    auto source = openSource(settings, path);
    const cv::Mat first = picture(*source, 0);
    cv::Ptr<cv::TrackerKCF> tracker;
    cv::Rect rectangle(36, 60, 48, 40);
    cv::Mat reference;
    if (stabilization) {
        reference = gray(first);
    } else {
        tracker = cv::TrackerKCF::create();
        tracker->init(first, rectangle);
    }
    QJsonArray samples;
    for (int frame = 0; frame < Frames; ++frame) {
        const cv::Mat current = frame == 0 ? first : picture(*source, frame);
        QJsonObject sample{{"frame", frame}};
        if (stabilization) {
            double response = 0;
            const cv::Point2d shift = cv::phaseCorrelate(reference, gray(current), cv::noArray(), &response);
            const bool valid = std::isfinite(response) && response >= 0.2
                && std::isfinite(shift.x) && std::isfinite(shift.y)
                && std::abs(shift.x) <= 16 && std::abs(shift.y) <= 16;
            sample.insert("valid", valid);
            sample.insert("x", valid ? shift.x : 0);
            sample.insert("y", valid ? shift.y : 0);
            sample.insert("response", std::isfinite(response) ? response : 0);
        } else {
            // 第零帧也执行 update，使 KCF 在指定初始画面完成模型训练。
            const bool found = tracker->update(current, rectangle);
            const bool valid = found && rectangle.x >= 0 && rectangle.y >= 0
                && rectangle.width > 0 && rectangle.height > 0
                && rectangle.x + rectangle.width <= Width && rectangle.y + rectangle.height <= Height;
            sample.insert("valid", valid);
            sample.insert("x", rectangle.x);
            sample.insert("y", rectangle.y);
            sample.insert("w", rectangle.width);
            sample.insert("h", rectangle.height);
        }
        samples.append(sample);
    }
    require(fileHash(path) == before, "source changed during analysis");
    const QJsonObject object{{"schema", 1}, {"kind", stabilization ? "stabilize" : "tracking"},
        {"source", sourceName}, {"sha256", QString::fromLatin1(before)}, {"width", Width},
        {"height", Height}, {"rate", "25/1"}, {"opencv", CV_VERSION},
        {"algorithm", stabilization ? "phaseCorrelate:first-frame:translation" : "TrackerKCF"},
        {"samples", samples}};
    const QByteArray bytes = QJsonDocument(object).toJson();
    QFile output(destination);
    require(output.open(QIODevice::WriteOnly | QIODevice::NewOnly), "refuse existing analysis output");
    require(output.write(bytes) == bytes.size() && output.flush(), "analysis output write failed");
}

std::unique_ptr<Mlt::Producer> analyzedMotionGraph(Mlt::Profile &settings,
    const QString &directory, const QString &scenario)
{
    const bool stabilization = scenario.startsWith("stabilize-analysis");
    const bool lost = scenario.startsWith("tracking-lost");
    const QString sourceName = stabilization ? "shake.mkv" : lost ? "lost.mkv" : "target.mkv";
    const QString sourcePath = QDir(directory).filePath(sourceName);
    const QByteArray digest = fileHash(sourcePath);
    auto input = openSource(settings, sourcePath);
    if (scenario.endsWith("disabled"))
        return input;
    const QString prefix = stabilization ? "stabilize" : lost ? "tracking-lost" : "tracking";
    const QString suffix = scenario.endsWith("corrected") ? "-corrected.json" : "-analysis.json";
    const QJsonArray samples = readSamples(QDir(directory).filePath(prefix + suffix), digest,
                                           stabilization ? "stabilize" : "tracking", sourceName);
    auto result = std::make_unique<Mlt::Tractor>(settings);
    if (stabilization) {
        Mlt::Producer background(settings, "colour", "#000000");
        background.set_in_and_out(0, Frames - 1);
        require(result->set_track(background, 0) == 0 && result->set_track(*input, 1) == 0,
                "stabilized track construction failed");
    } else {
        auto marker = openSource(settings, QDir(directory).filePath("marker.mkv"));
        require(result->set_track(*input, 0) == 0 && result->set_track(*marker, 1) == 0,
                "tracked overlay construction failed");
    }
    QStringList positions;
    for (int frame = 0; frame < Frames; ++frame) {
        const QJsonObject sample = samples.at(frame).toObject();
        const bool valid = sample.value("valid").toBool();
        // 分析不确定时不应用补偿；跟踪丢失时隐藏标记，不保留假定的旧位置。
        const double x = valid ? (stabilization ? -sample.value("x").toDouble() : sample.value("x").toDouble() - 36) : 0;
        const double y = valid ? (stabilization ? -sample.value("y").toDouble() : sample.value("y").toDouble() - 60) : 0;
        const int opacity = stabilization || valid ? 1 : 0;
        positions.append(QString("%1=%2 %3 320 180 %4").arg(frame)
            .arg(x, 0, 'g', 15).arg(y, 0, 'g', 15).arg(opacity));
    }
    Mlt::Transition transform(settings, "affine");
    require(transform.is_valid(), "analysis renderer requires affine");
    transform.set_in_and_out(0, Frames - 1);
    transform.set("distort", 1);
    transform.set("always_active", 1);
    transform.set("rect", positions.join(';').toLatin1().constData());
    result->plant_transition(transform, 0, 1);
    require(fileHash(sourcePath) == digest, "source changed during graph preparation");
    return result;
}

} // 命名空间 sceneforge::probe
