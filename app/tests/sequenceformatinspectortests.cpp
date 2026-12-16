#include "../src/media/sequenceformatinspector.h"
#include "../src/media/sequencesourcecontroller.h"
#include "../src/project/projectcontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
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
    const auto presets = i.deliveryPresets();
    require(presets.size() == 15, "missing general, 2160 or seven platform suggestion presets");
    const auto douyin = std::find_if(presets.cbegin(), presets.cend(), [](const auto& value) {
        return value.toMap().value("id").toString() == "douyin-cn";
    });
    require(douyin != presets.cend(), "missing Douyin suggestion template");
    const auto douyinMap = douyin->toMap();
    require(douyinMap.value("status").toString() == "suggestion_template"
        && douyinMap.value("fields").toList().size() == 10, "platform template lacks explicit provenance-state fields");
    bool sawUnknownOfficialLimit = false, sawProductSuggestion = false;
    for (const auto& item : douyinMap.value("fields").toList()) {
        const auto field = item.toMap();
        require(!field.value("region").toString().isEmpty() && !field.value("scene").toString().isEmpty()
            && !field.value("contentType").toString().isEmpty() && field.contains("source")
            && field.contains("lastVerifiedAt") && field.contains("reviewAfter"), "platform field lost its applicability/provenance record");
        sawUnknownOfficialLimit |= field.value("category") == "unknown" && field.value("status") == "待核实";
        sawProductSuggestion |= field.value("category") == "product_suggestion" && field.value("status") == "产品建议";
    }
    const auto platformComparison = i.compareDelivery(saved, target(), "douyin-cn");
    require(platformComparison.value("ready").toBool() && platformComparison.value("status").toString().contains("待核实")
        && sawUnknownOfficialLimit && sawProductSuggestion && platformComparison.value("rows").toList().size() > 5,
        "platform comparison hid unknown official fields or product advice");
    const QString customId = i.saveCustomDeliveryPreset({}, QStringLiteral("客户审片"), target(),
        QStringLiteral("未指定地区"), QStringLiteral("内部审片"), QStringLiteral("短剧预览"));
    require(customId.startsWith("custom-"), "could not save a custom delivery preset");
    auto customPresets = i.deliveryPresets();
    auto custom = std::find_if(customPresets.cbegin(), customPresets.cend(), [&](const auto& value) {
        return value.toMap().value("id").toString() == customId;
    });
    require(custom != customPresets.cend() && custom->toMap().value("status").toString() == "user_custom",
        "custom preset did not persist as user-defined");
    QVariantMap revisedTarget = target(); revisedTarget.insert("width", 1920); revisedTarget.insert("height", 1080);
    revisedTarget.insert("duration", "60 秒"); revisedTarget.insert("fileSize", "100 MiB");
    revisedTarget.insert("subtitleSafeArea", "底部 10%"); revisedTarget.insert("aiLabel", "客户交付标识说明");
    require(i.saveCustomDeliveryPreset(customId, QStringLiteral("客户审片修订"), revisedTarget,
        QStringLiteral("海外"), QStringLiteral("客户交付"), QStringLiteral("成片")) == customId,
        "could not update a custom delivery preset");
    customPresets = i.deliveryPresets();
    bool foundLimit = false;
    for (const auto& item : customPresets) if (item.toMap().value("id") == customId)
        for (const auto& field : item.toMap().value("fields").toList())
            foundLimit |= field.toMap().value("key") == "duration" && field.toMap().value("value") == "60 秒"
                && field.toMap().value("category") == "user_custom";
    require(foundLimit, "custom delivery limits were discarded or mislabeled as platform rules");
    QSettings legacySettings;
    QVariantMap legacyPreset = customPresets.last().toMap();
    legacyPreset.insert("id", "custom-legacy"); legacyPreset.insert("label", "Legacy local preset");
    QVariantMap conflictingPreset = legacyPreset; conflictingPreset.insert("id", customId);
    legacySettings.setValue("delivery/customPresets", QJsonDocument::fromVariant(QVariantList{legacyPreset, conflictingPreset}).toJson());
    require(i.importLegacyDeliveryPresets() && i.importLegacyDeliveryPresets(), "legacy preset migration failed");
    int legacyCount = 0;
    for (const auto& value : i.deliveryPresets()) {
        const auto item = value.toMap();
        if (item.value("id") == "custom-legacy") ++legacyCount;
        if (item.value("id") == customId) require(item.value("label") == QStringLiteral("客户审片修订"), "legacy import overwrote project preset");
    }
    require(legacyCount == 1 && legacySettings.contains("delivery/customPresets"), "migration duplicated preset or removed legacy settings");
    int customCount = 0;
    for (const auto& item : customPresets) if (item.toMap().value("id") == customId) ++customCount;
    require(customCount == 1 && i.setDeliveryPresetEnabled(customId, false), "custom preset update or deactivation failed");
    const auto afterCustomDisable = i.deliveryPresets();
    require(std::none_of(afterCustomDisable.cbegin(), afterCustomDisable.cend(), [&](const auto& value) {
            return value.toMap().value("id").toString() == customId;
        }), "disabled custom preset remained active");
    i.restoreDeliveryPresets();
    require(i.setDeliveryPresetEnabled("douyin-cn", false), "could not deactivate a platform template");
    auto activePresets = i.deliveryPresets();
    require(std::none_of(activePresets.cbegin(), activePresets.cend(), [](const auto& value) {
        return value.toMap().value("id").toString() == "douyin-cn";
    }), "disabled platform template remained active");
    i.restoreDeliveryPresets();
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
