#include "../src/project/projectcontroller.h"
#include "../src/project/trustcatalog.h"
#include "../src/project/trustriskrules.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QSqlQuery>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool condition, const QString& message) { if (!condition) throw std::runtime_error(message.toStdString()); }
void rulesAndHistory()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Risk fixture", "Original story", "series"), c.errorMessage());
    auto workspace = c.trustRiskWorkspace(); require(workspace.value("ready").toBool() && !workspace.value("current").toBool(), "initial state");
    QVariantMap rule = defaultTrustRiskRules().first().toMap();
    rule["kinds"] = QStringList{"project"}; rule["matcher"] = "contains"; rule["pattern"] = "Risk fixture";
    rule["source"] = "User custom restriction";
    require(c.saveTrustRiskRules(workspace, {rule}), c.errorMessage());
    require(!c.saveTrustRiskRules(workspace, {rule}), "stale rule update accepted");
    auto report = c.runTrustRiskReview(); require(report.value("current").toBool(), c.errorMessage());
    auto findings = report.value("report").toMap().value("findings").toList();
    require(findings.size() == 1 && findings.first().toMap().value("classification") == "rule_match", "keyword rule missing");
    auto findingId = findings.first().toMap().value("id").toString();
    require(!c.reviewTrustRisk(report, findingId, "ignored", ""), "ignored without reason");
    const auto story = c.currentProjectStory();
    require(c.reviewTrustRisk(report, findingId, "ignored", "Creative choice"), c.errorMessage());
    require(!c.reviewTrustRisk(report, findingId, "addressed", "Stale decision"), "old decision accepted");
    workspace = c.trustRiskWorkspace();
    require(workspace.value("report").toMap().value("findings").toList().first().toMap().value("status") == "ignored", "decision lost");
    const auto key = "project:" + c.currentProjectId();
    auto values = defaultTrustRights(); values["owner"] = "Changed owner";
    require(c.saveTrustRights(c.trustAssetSnapshot(key), values), c.errorMessage());
    require(!c.trustRiskWorkspace().value("current").toBool(), "changed rights did not invalidate risk report");
    require(!c.reviewTrustRisk(workspace, findingId, "addressed", "Old basis"), "stale basis accepted");
    report = c.runTrustRiskReview(); require(report.value("current").toBool(), c.errorMessage());
    require(report.value("report").toMap().value("findings").toList().first().toMap().value("status") == "open", "recheck retained stale ignore");
    require(c.currentProjectStory() == story, "risk handling rewrote story");
    const auto path = c.currentProjectPath(); require(c.closeProject() && c.openProject(path), c.errorMessage());
    require(c.trustRiskWorkspace().value("current").toBool(), "reopen lost current result");
    require(c.trustHistory(key).value("records").toList().size() >= 5, "history overwritten");
    rule["matcher"] = "regex"; require(!c.saveTrustRiskRules(c.trustRiskWorkspace(), {rule}), "unsupported matcher accepted");
    rule["matcher"] = "contains"; rule["pattern"] = ""; require(!c.saveTrustRiskRules(c.trustRiskWorkspace(), {rule}), "empty matcher accepted");
}
void voicesAndFonts()
{
    ProjectInfo info; info.id = "p"; ProjectDraft draft;
    MediaAssetDraft music; music.id = "audio"; music.mediaType = "audio"; draft.mediaAssets.append(music);
    VoiceAuthorizationDraft voice; voice.id = "voice"; voice.terms = defaultVoiceAuthorizationTerms();
    voice.terms["name"] = "Voice owner"; voice.assetLinks = {QVariantMap{{"assetId", "audio"}}}; draft.voiceAuthorizations.append(voice);
    EditSequenceDraft sequence; sequence.versionId = "film";
    SequenceAudioTrack track; SequenceAudioClip clip; clip.source.assetId = "audio"; track.clips.append(clip); sequence.audioTracks.append(track);
    SequenceSubtitleBinding binding; binding.id = "subtitle"; binding.style = defaultSequenceSubtitleStyle(0); binding.style->fontFamily = "Fixture Font";
    sequence.subtitleBindings.append(binding); draft.editSequences.append(sequence);
    const auto catalog = trustAssetCatalog(info, draft);
    require(catalog.contains("font:" + trustDigest(QStringLiteral("Fixture Font"))), "subtitle font absent");
    auto asset = assessTrustAsset("voice_authorization:voice", catalog, {});
    require(asset.value("affectedLocations").toList().size() >= 3, "voice warning not linked to film");
    const auto film = assessTrustAsset("sequence:film", catalog, {});
    bool found = false;
    for (const auto& value : film.value("rightsWarnings").toList())
        if (value.toMap().value("informationType") == "recorded_voice_authorization") found = true;
    require(found, "film misses voice authorization status");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("TrustRisk");
    try { rulesAndHistory(); voicesAndFonts(); std::cout << "Trust risk tests passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
