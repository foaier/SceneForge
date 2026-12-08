#include "../src/media/sequenceformatinspector.h"
#include "../src/media/sequencesourcecontroller.h"
#include "../src/project/projectcontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <functional>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer clock; clock.start();
    while (!done() && clock.elapsed() < 30000) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2); }
    require(done(), "asynchronous timeout");
}
QByteArray bytes(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& value)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(value) == value.size(), file.errorString()); }
QVariantMap target()
{ return {{"width", 1080}, {"height", 1920}, {"channels", 2}, {"rateNumerator", 30}, {"rateDenominator", 1}}; }
struct Fixture {
    QTemporaryDir root; project::ProjectController projects;
    media::SequenceSourceController sources; media::SequenceFormatInspector inspector;
    QString version, shot, wave;
    explicit Fixture(const QString& worker) : sources(&projects, nullptr, worker), inspector(&projects, nullptr, worker) {
        require(projects.setLibraryRoot(root.path()) && projects.createProject("Inspect", {}, "series")
            && projects.createScene() && projects.createShot(projects.scenes()[0].toMap()["id"].toString()), projects.errorMessage());
        shot = projects.shots()[0].toMap()["id"].toString();
        version = projects.createEditSequence(projects.editSequenceSnapshot(), "Cut", "中文", 25, 1, 320, 180);
        require(!version.isEmpty(), projects.errorMessage());
        wave = root.filePath("mono.wav"); require(writeSilentWave(wave, 700), "wave fixture");
        require(projects.importShotMediaAsset(shot, "audio", QUrl::fromLocalFile(wave), "audio_other"), projects.errorMessage());
    }
    QVariantMap baseline() { return projects.editSequenceSnapshot(version); }
    void add(const QString& type, int start = 0) {
        const auto tracks = baseline()["sequence"].toMap()[type == "audio" ? "audioTracks" : "videoTracks"].toList();
        const auto choices = sources.choices(baseline(), type); require(!choices.isEmpty(), "missing choice");
        require(sources.add(baseline(), tracks[0].toMap()["id"].toString(), choices[0].toMap()["key"].toString(), 0, start), sources.message());
        waitFor([&] { return !sources.busy(); }); require(sources.status() == "completed", sources.message());
    }
    void check() {
        require(inspector.start(baseline(), target()), inspector.message());
        waitFor([&] { return !inspector.busy(); }); require(inspector.status() == "completed", inspector.message());
        require(!projects.audioIoBusy(), "inspection leaked media lock");
    }
};
void inspect(const QString& worker, const QString& encoder)
{
    Fixture f(worker); auto& i = f.inspector; const auto empty = f.baseline();
    f.check(); require(i.rows().isEmpty() && f.baseline() == empty, "empty inspection mutated project");
    f.add("audio"); f.add("audio", 48000);
    const auto video = f.root.filePath("picture.mp4"); QProcess process;
    process.start(encoder, {"-v", "error", "-f", "lavfi", "-i", "color=c=red:s=160x90:r=25:d=0.5",
        "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
        "-c:v", "libopenh264", "-pix_fmt", "yuv420p", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
        "-color_range", "tv", "-chroma_sample_location", "left", video});
    require(process.waitForFinished(30000) && process.exitCode() == 0, QString::fromUtf8(process.readAllStandardError()));
    require(f.projects.importShotMediaAsset(f.shot, "video", QUrl::fromLocalFile(video), "picture"), f.projects.errorMessage());
    f.add("video"); const auto saved = f.baseline(), history = f.projects.editSequenceHistory(saved);
    f.check(); require(i.rows().size() == 3 && !i.checkedAt().isEmpty() && f.baseline() == saved
        && f.projects.editSequenceHistory(saved) == history, "inspection wrote content/history or missed duplicate references");
    int audio = 0, picture = 0;
    for (const auto& item : i.rows()) {
        const auto row = item.toMap(), facts = row["facts"].toMap();
        if (row["mediaType"] == "audio") {
            ++audio; require(facts["sampleRate"] == 16000 && facts["channels"] == 1
                && row["description"].toString().contains("48000") && row["description"].toString().contains("同声"), "real audio facts/impact missing");
        } else {
            ++picture; require(facts["width"] == 160 && facts["height"] == 90 && facts["rateNumerator"] == 25
                && row["description"].toString().contains("16:9 → 9:16") && row["description"].toString().contains("抽取"), "real video facts/impact missing");
        }
    }
    require(audio == 2 && picture == 1, "wrong stream/clip association");
    const auto compare = i.compareDelivery(saved, target(), "portrait-30");
    require(compare["ready"].toBool() && compare["rows"].toList().size() == 5, "missing delivery comparison");
    for (const auto& item : compare["rows"].toList()) require(!item.toMap()["different"].toBool(), "matching preset reported a difference");
    const auto different = i.compareDelivery(saved, target(), "landscape-25"); int differences = 0;
    for (const auto& item : different["rows"].toList()) if (item.toMap()["different"].toBool()) ++differences;
    require(differences == 4 && f.baseline() == saved && !i.compareDelivery(saved, target(), "invalid")["ready"].toBool(), "delivery comparison applied changes or missed differences");
    require(i.start(saved, target()), i.message()); i.cancel(); waitFor([&] { return !i.busy(); });
    require(i.status() == "cancelled" && i.rows().isEmpty() && f.baseline() == saved, "cancelled report remained valid");
    require(i.start(saved, target()), i.message()); i.reset(); waitFor([&] { return !i.busy(); });
    require(i.status() == "idle" && i.rows().isEmpty() && !f.projects.audioIoBusy(), "closed dialog published a late report");
    f.check(); require(f.projects.renameEditSequence(f.baseline(), "Changed"), f.projects.errorMessage());
    require(i.status() == "stale" && i.rows().isEmpty() && i.checkedAt().isEmpty(), "changed project retained verification");
    require(!i.start(saved, target()) && !i.compareDelivery(saved, target(), "portrait-30")["ready"].toBool(), "stale context accepted");
    media::SequenceFormatInspector unavailable(&f.projects, nullptr, f.root.filePath("absent-worker.exe"));
    require(unavailable.start(f.baseline(), target()), unavailable.message()); waitFor([&] { return !unavailable.busy(); });
    require(unavailable.status() == "failed" && unavailable.rows().isEmpty() && !f.projects.audioIoBusy(), "missing worker fabricated properties");
    const auto asset = f.projects.mediaAssets().first().toMap();
    const auto path = QDir(f.projects.currentProjectPath()).filePath(asset["relativePath"].toString());
    const auto original = bytes(path); auto changed = original; changed[changed.size() - 1] ^= 1; write(path, changed);
    const auto current = f.baseline(); require(i.start(current, target()), i.message()); waitFor([&] { return !i.busy(); });
    require(i.status() == "failed" && i.rows().isEmpty() && f.baseline() == current && bytes(path) == changed,
        "changed original accepted, overwritten, or partial report published");
    write(path, original); f.check();
    require(f.projects.closeProject(), f.projects.errorMessage());
    require(i.rows().isEmpty() && !i.start(current, target()), "closed project reused report");
    std::cout << "PASS real video/audio facts, duplicate references, read-only differences, cancel/reset/stale, missing worker and changed source rejection/retry\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir config;
    QCoreApplication::setOrganizationName("SceneForgeFormatInspectorTests"); QCoreApplication::setApplicationName("Inspect");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    try { require(app.arguments().size() == 3, "probe worker and encoder required"); inspect(app.arguments()[1], app.arguments()[2]); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
