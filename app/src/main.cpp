#include "media/soundmixpreviewcontroller.h"
#include "media/sequencesourcecontroller.h"
#include "media/sequenceformatinspector.h"
#include "media/mediacapabilitycontroller.h"
#include "media/videoproxycontroller.h"
#include "media/sequencepreviewcontroller.h"
#include "media/sequenceexportcontroller.h"
#include "media/mediaextractioncontroller.h"
#include "media/mediaprocessingcontroller.h"
#include "media/sequenceeffectreferencecontroller.h"
#include "media/sequencemotioncontroller.h"
#include "media/displayscopesimageprovider.h"
#include <QGuiApplication>
#include <QIcon>
#include <QQuickStyle>
#include <QQmlContext>
#include <QQmlApplicationEngine>
#include <QQmlError>
#include <QDebug>

#include "ai/aisettingscontroller.h"
#include "ai/aigenerationcontroller.h"
#include "ai/aiimagegenerationcontroller.h"
#include "ai/aivideogenerationcontroller.h"
#include "platform/windowscredentialstore.h"
#include "project/projectcontroller.h"
#include "project/maskgeometrycontroller.h"
#include "documents/documentimportcontroller.h"
#include "documents/documentexportcontroller.h"
#include "media/dialogueaudiocontroller.h"
#include "media/audiosignalcheckcontroller.h"
#include "media/mediatemporarycleanupcontroller.h"
#include <QTimer>
#include "media/speechgenerationcontroller.h"
#include "media/speechbatchcontroller.h"
#include "media/dialoguemediacheckcontroller.h"
#include "media/dialoguemediabatchcontroller.h"
#include "media/dialoguepreviewcontroller.h"
#include "media/previewimageprovider.h"
#include "media/soundaudiocontroller.h"

int main(int argc, char* argv[])
{
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForge"));
    QCoreApplication::setApplicationName(QStringLiteral("SceneForge"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/qt/qml/SceneForge/qml/icons/mark.svg")));

    sceneforge::media::MediaTemporaryCleanupController mediaTemporaryCleanupController;
    sceneforge::project::ProjectController projectController;
    sceneforge::project::MaskGeometryController maskGeometryController;
    sceneforge::media::DialogueAudioController dialogueAudioController(&projectController);
    sceneforge::media::AudioSignalCheckController audioSignalCheckController(&projectController);
    sceneforge::media::SpeechGenerationController speechGenerationController(&projectController);
    sceneforge::media::SpeechBatchController speechBatchController(&projectController, &speechGenerationController);
    sceneforge::media::DialogueMediaCheckController dialogueMediaCheckController(&projectController);
    sceneforge::media::DialogueMediaBatchController dialogueMediaBatchController(&projectController);
    sceneforge::media::DialoguePreviewController dialoguePreviewController(&projectController);
    sceneforge::media::SoundMixPreviewController soundMixPreviewController(&projectController);
    sceneforge::media::SequenceSourceController sequenceSourceController(&projectController);
    sceneforge::media::SequenceFormatInspector sequenceFormatInspector(&projectController);
    sceneforge::media::MediaCapabilityController mediaCapabilityController(&projectController);
    sceneforge::media::VideoProxyController videoProxyController(&projectController);
    sceneforge::media::SequencePreviewController sequencePreviewController(&projectController);
    sceneforge::media::SequenceExportController sequenceExportController(&projectController);
    sceneforge::media::MediaExtractionController mediaExtractionController(&projectController);
    sceneforge::media::MediaProcessingController mediaProcessingController;
    sceneforge::media::SequenceEffectReferenceController sequenceEffectReferenceController(&projectController);
    sceneforge::media::SequenceMotionController sequenceMotionController(&projectController);
    sceneforge::media::SoundAudioController soundAudioController(&projectController);
    sceneforge::documents::DocumentImportController documentImportController(&projectController);
    sceneforge::documents::DocumentExportController documentExportController(&projectController);
    sceneforge::platform::WindowsCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController aiSettingsController(&credentialStore);
    sceneforge::ai::AiGenerationController aiGenerationController(
        &projectController, &aiSettingsController, &credentialStore);
    sceneforge::ai::AiImageGenerationController aiImageGenerationController(
        &projectController, &aiSettingsController, &credentialStore);
    sceneforge::ai::AiVideoGenerationController aiVideoGenerationController(
        &projectController, &aiSettingsController, &credentialStore);

    // Destroy QML bindings and image providers before the context-property
    // objects they observe, so shutdown cannot reevaluate them against null.
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("projectController", &projectController);
    engine.rootContext()->setContextProperty("maskGeometryController", &maskGeometryController);
    engine.rootContext()->setContextProperty("mediaTemporaryCleanupController", &mediaTemporaryCleanupController);
    engine.rootContext()->setContextProperty("dialogueAudioController", &dialogueAudioController);
    engine.rootContext()->setContextProperty("audioSignalCheckController", &audioSignalCheckController);
    engine.rootContext()->setContextProperty("speechGenerationController", &speechGenerationController);
    engine.rootContext()->setContextProperty("speechBatchController", &speechBatchController);
    engine.rootContext()->setContextProperty("dialogueMediaCheckController", &dialogueMediaCheckController);
    engine.rootContext()->setContextProperty("dialogueMediaBatchController", &dialogueMediaBatchController);
    engine.rootContext()->setContextProperty("dialoguePreviewController", &dialoguePreviewController);
    engine.addImageProvider("dialogue-preview", new sceneforge::media::PreviewImageProvider(dialoguePreviewController.frames()));
    engine.rootContext()->setContextProperty("soundMixPreviewController", &soundMixPreviewController);
    engine.rootContext()->setContextProperty("sequenceSourceController", &sequenceSourceController);
    engine.rootContext()->setContextProperty("sequenceFormatInspector", &sequenceFormatInspector);
    engine.rootContext()->setContextProperty("mediaCapabilityController", &mediaCapabilityController);
    engine.rootContext()->setContextProperty("videoProxyController", &videoProxyController);
    engine.rootContext()->setContextProperty("sequencePreviewController", &sequencePreviewController);
    engine.rootContext()->setContextProperty("sequenceExportController", &sequenceExportController);
    engine.rootContext()->setContextProperty("mediaExtractionController", &mediaExtractionController);
    engine.rootContext()->setContextProperty("mediaProcessingController", &mediaProcessingController);
    engine.rootContext()->setContextProperty("sequenceEffectReferenceController", &sequenceEffectReferenceController);
    engine.rootContext()->setContextProperty("sequenceMotionController", &sequenceMotionController);
    engine.addImageProvider("sequence-preview", new sceneforge::media::PreviewImageProvider(sequencePreviewController.frames()));
    engine.addImageProvider("sequence-scopes", new sceneforge::media::DisplayScopesImageProvider(sequencePreviewController.scopes()->images()));
    engine.addImageProvider("sound-mix-preview", new sceneforge::media::PreviewImageProvider(soundMixPreviewController.frames()));
    engine.rootContext()->setContextProperty("soundAudioController", &soundAudioController);
    engine.rootContext()->setContextProperty("documentImportController", &documentImportController);
    engine.rootContext()->setContextProperty("documentExportController", &documentExportController);
    engine.rootContext()->setContextProperty("aiSettingsController", &aiSettingsController);
    engine.rootContext()->setContextProperty("aiGenerationController",
                                             &aiGenerationController);
    engine.rootContext()->setContextProperty("aiImageGenerationController",
                                             &aiImageGenerationController);
    engine.rootContext()->setContextProperty("aiVideoGenerationController",
                                             &aiVideoGenerationController);
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &application,
                     [](const QList<QQmlError>& warnings) {
                         for (const QQmlError& warning : warnings) {
                             qCritical().noquote() << warning.toString();
                         }
                     });

    engine.loadFromModule("SceneForge", "Main");

    if (engine.rootObjects().isEmpty()) {
        qCritical() << "Unable to load the main application window.";
        return -1;
    }

    QTimer::singleShot(0, &mediaTemporaryCleanupController, [&mediaTemporaryCleanupController] { mediaTemporaryCleanupController.start(); });
    return application.exec();
}
