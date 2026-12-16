#include "../src/project/projectcontroller.h"
#include "../src/project/trustcatalog.h"
#include "../src/project/trustlabelrules.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QSqlQuery>
#include <QSqlError>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QUuid>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void domain()
{
    ProjectDraft draft; ProjectInfo info; info.id = id(); info.name = "Fixture";
    MediaAssetDraft music; music.id = id(); music.sourceName = "Music"; music.mediaType = "audio";
    draft.mediaAssets.append(music);
    for (int i = 0; i < 2; ++i) {
        EditSequenceDraft sequence; sequence.versionId = id(); sequence.revisionId = id(); sequence.name = QString::number(i);
        SequenceAudioTrack track; track.id = id(); SequenceAudioClip clip; clip.id = id(); clip.source.assetId = music.id;
        track.clips.append(clip); sequence.audioTracks.append(track); draft.editSequences.append(sequence);
    }
    const auto catalog = trustAssetCatalog(info, draft); const auto key = "media:" + music.id;
    auto values = defaultTrustRights(); values["owner"] = "Fixture owner"; values["evidenceNote"] = "User declared license";
    values["status"] = "confirmed"; values["validUntil"] = "2026-01-01";
    QVariantMap records{{key, QVariantMap{{"recordId", id()}, {"data", values}}}};
    QString error; require(validateTrustRights(values, key, catalog, records, &error), error);
    const auto asset = assessTrustAsset(key, catalog, records, QDate(2026, 12, 15));
    require(asset.value("rightsWarnings").toList().first().toMap().value("status") == "expired", "expiry not evaluated");
    require(asset.value("affectedLocations").toList().size() == 3, "not all sequence/project uses located");
    auto derivative = defaultTrustRights(); derivative["sourceKeys"] = QStringList{key};
    const auto versionKey = "sequence:" + draft.editSequences.first().versionId;
    require(validateTrustRights(derivative, versionKey, catalog, records, &error), error);
    values["sourceKeys"] = QStringList{versionKey};
    require(!validateTrustRights(values, key, catalog, records, &error), "cyclic source accepted");
    values["sourceKeys"] = QStringList{"media:" + id()};
    require(!validateTrustRights(values, key, catalog, records, &error), "missing source accepted");
    for (const auto& state : {"confirmed", "restricted", "pending", "expired", "unusable"}) {
        auto entry = defaultTrustRights(); entry["status"] = state; entry["owner"] = "Owner"; entry["evidenceNote"] = "Declaration";
        require(validateTrustRights(entry, key, catalog, {}, &error), error);
    }
    auto invalid = defaultTrustRights(); invalid["sourceKeys"] = QVariantList{true};
    require(!validateTrustRights(invalid, key, catalog, {}, &error), "non-string source identity accepted");
    const QVariantMap credentials{{key, QVariantMap{{"data", QVariantMap{{"state", "recognized"}, {"sourceSha256", "fixture"}}}}}};
    const auto labels = assessTrustLabels({{"region", "中国"}, {"includeVisibleLabel", true}},
        assessTrustAsset(versionKey, catalog, records), credentials);
    require(labels.value("status") == "undetermined" && labels.value("visibleStatus") == "will_add"
        && labels.value("credentialStatus") == "source_credentials_will_be_lost"
        && labels.value("credentialLosses").toList().first().toMap().value("key") == key,
        "visible label hid source credential loss or assumed legal applicability");
}
void lifecycle()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Rights", {}, "series"), c.errorMessage());
    const auto key = "project:" + c.currentProjectId(); const auto original = c.trustAssetSnapshot(key);
    require(original.value("ready").toBool(), "missing initial snapshot");
    auto values = defaultTrustRights(); values["owner"] = "Declared owner"; values["status"] = "confirmed";
    values["evidenceNote"] = "Offline consent, not verified by app"; values["origin"] = "human";
    values["licenseType"] = "Limited agreement"; values["regions"] = "Test region";
    values["restrictions"] = "Festival only"; values["attribution"] = "Credit owner"; values["commercialUse"] = "restricted";
    require(c.saveTrustRights(original, values), c.errorMessage());
    require(!c.saveTrustRights(original, values), "stale update accepted");
    auto current = c.trustAssetSnapshot(key);
    require(current.value("asset").toMap().value("userDeclaration").toMap() == values, "rights fields lost");
    require(c.acknowledgeTrustAsset(current), c.errorMessage()); current = c.trustAssetSnapshot(key);
    require(!current.value("asset").toMap().value("needsReview").toBool(), "explicit review not saved");
    values["owner"] = "Corrected owner"; require(c.saveTrustRights(current, values), c.errorMessage());
    require(c.trustAssetSnapshot(key).value("asset").toMap().value("needsReview").toBool(), "changed rights kept review");
    require(!c.acknowledgeTrustAsset(current), "stale review accepted");
    values["owner"] = "Declared owner"; require(c.saveTrustRights(c.trustAssetSnapshot(key), values), c.errorMessage());
    require(c.trustAssetSnapshot(key).value("asset").toMap().value("needsReview").toBool(), "reverting rights restored old review");
    require(c.trustHistory(key).value("records").toList().size() == 4, "history overwritten");
    const auto path = c.currentProjectPath(); require(c.closeProject() && c.openProject(path), c.errorMessage());
    require(c.trustAssetSnapshot(key).value("asset").toMap().value("userDeclaration").toMap() == values, "reopen lost rights");
    require(c.closeProject(), c.errorMessage());
    ProjectRepository repository; ProjectInfo info; QString error;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &info, &error), error);
    const auto record = repository.trustRecords("trust_rights", &error).value(key).toMap();
    require(!repository.appendTrustRecord("trust_rights", key, values, "stale", &error), "repository stale write accepted");
    require(repository.trustRecords("trust_rights", &error).value(key).toMap() == record, "rejected write changed state");
    repository.closeProject();
    const auto package = root.filePath("rights.sfpackage"); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, package, ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(package, root.path(), &restored, &error), error);
    require(repository.openProject(restored.path, &info, &error), error);
    const auto restoredKey = "project:" + restored.id;
    require(repository.trustRecords("trust_rights", &error).value(restoredKey).toMap().value("data").toMap() == values, "full package lost rights");
    repository.closeProject();
    require(c.openProject(restored.path), c.errorMessage());
    const auto restoredSnapshot = c.trustAssetSnapshot(restoredKey);
    require(restoredSnapshot.value("ready").toBool()
        && restoredSnapshot.value("asset").toMap().value("userDeclaration").toMap() == values
        && restoredSnapshot.value("asset").toMap().value("needsReview").toBool(), "restored rights not editable or kept old review");
}
void identicalContentDerivation()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Derivative", {}, "series") && c.createScene()
        && c.createShot(c.scenes().first().toMap().value("id").toString()), c.errorMessage());
    const auto shot = c.shots().first().toMap().value("id").toString();
    const auto path = root.filePath("source.wav"); QFile input(path);
    require(input.open(QIODevice::WriteOnly) && input.write("synthetic import fixture") > 0, "write fixture"); input.close();
    require(c.importShotMediaAsset(shot, "audio", QUrl::fromLocalFile(path), "audio_other"), c.errorMessage());
    const auto original = c.mediaAssets().first().toMap();
    QFile sidecar(root.filePath("source.sceneforge.json"));
    const auto metadata = QJsonDocument::fromVariant(QVariantMap{{"outputSha256", original.value("sha256")},
        {"sourceAssetId", original.value("id")}, {"sourceSha256", original.value("sha256")}}).toJson();
    require(sidecar.open(QIODevice::WriteOnly) && sidecar.write(metadata) == metadata.size(), "write derivation"); sidecar.close();
    require(c.importShotMediaAsset(shot, "audio", QUrl::fromLocalFile(path), "audio_other") && c.mediaAssets().size() == 2,
        "byte-identical derivative lost distinct provenance");
    QString derived;
    for (const auto& asset : c.mediaAssets()) if (asset.toMap().value("id") != original.value("id")) derived = asset.toMap().value("id").toString();
    const auto sources = c.trustAssetSnapshot("media:" + derived).value("asset").toMap().value("sourceAssets").toList();
    require(sources.size() == 1 && sources.first().toMap().value("key") == "media:" + original.value("id").toString(), "derivative source missing");
    require(c.importShotMediaAsset(shot, "audio", QUrl::fromLocalFile(path), "audio_other") && c.mediaAssets().size() == 2,
        "same content and same provenance were not deduplicated");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("TrustRights");
    try { domain(); lifecycle(); identicalContentDerivation(); std::cout << "Trust rights tests passed\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
