#include "../src/media/speechbatchcontroller.h"
#include "../src/project/projectcontroller.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QTimer>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer clock; clock.start();
    while (!predicate() && clock.elapsed() < 20000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(predicate(), "batch timed out");
}
QString add(project::ProjectController& c, const QString& character, const QString& language, const QString& text)
{
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", text}, {"language", language},
        {"speakerKind", character.isEmpty() ? "narration" : "character"}, {"characterId", character}, {"delivery", QVariantMap{}}}), c.errorMessage());
    return c.dialogueLines().last().toMap().value("id").toString();
}
void verify(const QString& root, const platform::NativeSpeechVoice& voice)
{
    project::ProjectController c; media::SpeechGenerationController catalogue(&c); media::SpeechBatchController batch(&c, &catalogue);
    require(catalogue.refreshVoices(), catalogue.message()); waitFor([&] { return !catalogue.busy(); });
    require(c.setLibraryRoot(root) && c.createProject("Speech batch", {}, "series") && c.createBibleItem("character", "阿青", {}), c.errorMessage());
    const auto character = c.bibleItems().first().toMap().value("id").toString();
    const auto first = add(c, character, "中文", "明天见。"), bad = add(c, character, "中文", QString(2001, QChar(0x5929))),
        last = add(c, character, "中文", "一路平安。");
    const auto english = add(c, character, "English", "See you."), narration = add(c, {}, "中文", "旁白保持不变。");
    const auto englishBefore = c.dialogueAudioSnapshot(english), narrationBefore = c.dialogueAudioSnapshot(narration);
    require(batch.prepare("character", character, "中文") && batch.rows().size() == 3, batch.message());
    require(!batch.generate(voice.id, 0, false), "Unconfirmed batch accepted");
    require(batch.generate(voice.id, 0, true), batch.message()); waitFor([&] { return !batch.busy(); });
    auto rows = batch.rows();
    require(rows[0].toMap().value("previewReady").toBool() && rows[1].toMap().value("status") == "failed"
        && rows[2].toMap().value("previewReady").toBool(), "One failure stopped or corrupted independent results");
    require(c.dialogueAudioSnapshot(first).value("candidates").toList().isEmpty()
        && c.dialogueAudioSnapshot(english) == englishBefore && c.dialogueAudioSnapshot(narration) == narrationBefore, "Batch wrote without retention or included other language/speaker");
    require(!batch.prepare("narration", {}, "中文"), "Replan discarded existing previews");
    const auto lastOrigin = rows[2].toMap().value("previewInfo");
    require(batch.retain(0, "首句生成"), batch.message()); waitFor([&] { return !batch.busy(); });
    require(batch.rows()[0].toMap().value("completed").toBool() && batch.rows()[2].toMap().value("previewInfo") == lastOrigin
        && !batch.retry(0, voice.id, 0, true), "Retaining first destroyed remaining preview or allowed duplicate generation");
    batch.discardRow(2); require(!batch.rows()[2].toMap().value("previewReady").toBool(), "Row discard failed");
    require(batch.retry(2, voice.id, 5, true), batch.message()); waitFor([&] { return !batch.busy(); });
    require(batch.rows()[2].toMap().value("previewInfo").toMap().value("rate") == 5, "Individual retry ignored override");
    require(c.saveDialogueLine(c.dialogueLineSnapshot(bad), {{"text", "修正后的台词"}, {"language", "中文"},
        {"speakerKind", "character"}, {"characterId", character}, {"delivery", QVariantMap{}}}), c.errorMessage());
    require(batch.retry(1, voice.id, 0, true), batch.message()); waitFor([&] { return !batch.busy(); });
    require(batch.rows()[1].toMap().value("status") == "stale" && batch.rows()[2].toMap().value("previewReady").toBool(), "Retry silently regenerated changed input or discarded unrelated row");
    batch.discard(); waitFor([&] { return batch.rows().isEmpty(); });
    require(c.dialogueAudioSnapshot(first).value("candidates").toList().size() == 1, "Discard deleted durable candidate");
    require(batch.prepare("character", character, "中文", 0, 3), batch.message());
    bool stopped = false;
    const auto connection = QObject::connect(&batch, &media::SpeechBatchController::changed, &batch, [&] {
        if (!stopped && !batch.rows().isEmpty() && batch.rows()[0].toMap().value("previewReady").toBool()) { stopped = true; batch.cancel(); }
    });
    require(batch.generate(voice.id, 0, true), batch.message()); waitFor([&] { return !batch.busy(); }); QObject::disconnect(connection);
    require(stopped && batch.rows()[0].toMap().value("previewReady").toBool()
        && !batch.rows()[1].toMap().value("attempted").toBool() && !c.audioIoBusy(), "Cancellation lost finished preview or started next row");
    require(batch.retry(1, voice.id, 0, true), batch.message()); waitFor([&] { return !batch.busy(); });
    require(batch.rows()[1].toMap().value("previewReady").toBool() && batch.rows()[0].toMap().value("previewReady").toBool(), "Retry after cancellation lost completed result");
    batch.discard(); waitFor([&] { return batch.rows().isEmpty(); });
    // 超过一批的角色仍可按起点分段选择，避免“请分段”却没有实际入口。
    std::atomic_bool stop(false); const auto available = platform::installedNativeSpeechVoices(stop);
    for (const auto& englishVoice : available.voices) if (englishVoice.language == "en-US") {
        const auto chineseBefore = c.dialogueAudioSnapshot(first);
        require(batch.prepare("character", character, "English") && batch.generate(englishVoice.id, 0, true), batch.message());
        waitFor([&] { return !batch.busy(); });
        require(batch.rows().size() == 1 && batch.rows()[0].toMap().value("previewInfo").toMap().value("voiceLanguage") == "en-US", "English voice not applied");
        require(batch.retain(0, "English voice"), batch.message()); waitFor([&] { return !batch.busy(); });
        require(batch.rows()[0].toMap().value("completed").toBool() && c.dialogueAudioSnapshot(first) == chineseBefore
            && c.dialogueAudioSnapshot(english).value("candidates").toList().size() == 1, "English retained over Chinese");
        batch.discard(); waitFor([&] { return batch.rows().isEmpty(); });
    }
    for (int i = 0; i < 19; ++i) add(c, character, "中文", QStringLiteral("分段 %1").arg(i));
    require(batch.prepare("character", character, "中文", 20, 20) && batch.rows().size() == 2, "Large role cannot select trailing batch");
    batch.discard(); waitFor([&] { return batch.rows().isEmpty(); });
    require(c.closeProject(), c.errorMessage());
    std::cout << "PASS batch role/language/range filtering, real independent results, no automatic retain, partial failure, single retry, stale rejection, cancellation keeps finished previews and durable candidates\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SpeechBatchTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("system-settings"));
    std::atomic_bool stop(false); const auto voices = platform::installedNativeSpeechVoices(stop);
    if (voices.voices.isEmpty()) return 77;
    auto voice = voices.voices.first(); for (const auto& item : voices.voices) if (item.language == "zh-CN") voice = item;
    try { verify(root.path(), voice); return 0; } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
