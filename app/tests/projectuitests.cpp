#include "../src/media/soundmixpreviewcontroller.h"
#include "../src/media/sequencesourcecontroller.h"
#include "../src/media/sequenceformatinspector.h"
#include "../src/media/mediacapabilitycontroller.h"
#include "../src/media/videoproxycontroller.h"
#include "../src/media/sequencepreviewcontroller.h"
#include "../src/media/sequenceeffectreferencecontroller.h"
#include "../src/media/sequencemotioncontroller.h"
#include "../src/media/displayscopesimageprovider.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/maskgeometrycontroller.h"
#include "../src/documents/documentimportcontroller.h"
#include "../src/documents/documentexportcontroller.h"
#include "../src/ai/aisettingscontroller.h"
#include "../src/ai/aicredentialstore.h"
#include "../src/ai/aigenerationcontroller.h"
#include "../src/ai/aiimagegenerationcontroller.h"
#include "../src/ai/aivideogenerationcontroller.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/media/audiosignalcheckcontroller.h"
#include "../src/media/mediatemporarycleanupcontroller.h"
#include "../src/media/speechgenerationcontroller.h"
#include "../src/media/speechbatchcontroller.h"
#include "../src/media/dialoguemediacheckcontroller.h"
#include "../src/media/dialoguemediabatchcontroller.h"
#include "../src/media/dialoguepreviewcontroller.h"
#include "../src/media/previewimageprovider.h"
#include "videofixture.h"
#include "../src/media/soundaudiocontroller.h"
#include "wavefixture.h"
#include "highresolutionwavefixture.h"
#include "mp3fixture.h"
#include "projectremovaltestbackend.h"
#include "nativefiledialogdriver.h"
#include "nativeaccessibilityprobe.h"

#include <QCoreApplication>
#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHash>
#include <QImage>
#include <QNetworkProxy>
#include <QQmlEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtQuickTest/quicktest.h>

#include <cmath>
#include <memory>

class ProjectUiTestCredentialStore final : public sceneforge::ai::AiCredentialStore {
public:
    bool store(const QString& profileId, const QString& secret,
               QString* errorMessage) override
    {
        if (profileId.isEmpty() || secret.isEmpty()) {
            if (errorMessage) *errorMessage = QStringLiteral("测试凭据无效。");
            return false;
        }
        m_credentials.insert(profileId, secret);
        if (errorMessage) errorMessage->clear();
        return true;
    }

    bool retrieve(const QString& profileId, QString* secret,
                  QString* errorMessage) const override
    {
        const auto credential = m_credentials.constFind(profileId);
        if (credential == m_credentials.cend() || secret == nullptr) {
            if (errorMessage) *errorMessage = QStringLiteral("测试凭据不存在。");
            return false;
        }
        *secret = credential.value();
        if (errorMessage) errorMessage->clear();
        return true;
    }

    bool remove(const QString& profileId, QString* errorMessage) override
    {
        m_credentials.remove(profileId);
        if (errorMessage) errorMessage->clear();
        return true;
    }

    bool contains(const QString& profileId) const override
    {
        return m_credentials.contains(profileId);
    }

private:
    QHash<QString, QString> m_credentials;
};

class ProjectUiTestSetup final : public QObject {
    Q_OBJECT

public:
    Q_INVOKABLE QVariantMap windowPixel(QObject* object, double x, double y) const
    {
        auto* window = qobject_cast<QQuickWindow*>(object);
        if (!window || !std::isfinite(x) || !std::isfinite(y)
            || x < 0 || y < 0 || x >= window->width() || y >= window->height()) return {{"valid", false}};
        // 从实际窗口截图取样，并将逻辑位置映射到设备像素；高 DPI 下不能直接裁切逻辑坐标。
        const auto snapshot = window->grabWindow();
        if (snapshot.isNull()) return {{"valid", false}};
        const int pixelX = int(x * snapshot.width() / window->width());
        const int pixelY = int(y * snapshot.height() / window->height());
        const auto color = snapshot.pixelColor(pixelX, pixelY);
        return {{"valid", true}, {"red", color.red()}, {"green", color.green()},
            {"blue", color.blue()}, {"alpha", color.alpha()}};
    }

    Q_INVOKABLE QVariantMap captureWindow(QObject* object, const QString& path) const
    {
        auto* window = qobject_cast<QQuickWindow*>(object);
        if (!window) return {};
        // 截取完整设备像素图，避免 Quick Test 对高 DPI 图像按逻辑尺寸裁切。
        const auto snapshot = window->grabWindow();
        return {{"saved", !snapshot.isNull() && snapshot.save(path)}, {"width", snapshot.width()},
            {"height", snapshot.height()}, {"ratio", window->devicePixelRatio()}};
    }

    Q_INVOKABLE QVariantMap accessibleState(QObject* object) const
    {
        // 查询 Qt 向辅助技术暴露的真实接口，不能以 QML 属性存在替代接口可读取。
        const auto* accessible = QAccessible::queryAccessibleInterface(object);
        if (accessible == nullptr || !accessible->isValid()) return {};
        const auto state = accessible->state();
        return {{"name", accessible->text(QAccessible::Name)},
            {"description", accessible->text(QAccessible::Description)},
            {"role", static_cast<int>(accessible->role())}, {"disabled", bool(state.disabled)},
            {"focusable", bool(state.focusable)}, {"focused", bool(state.focused)},
            {"checkable", bool(state.checkable)}, {"checked", bool(state.checked)}, {"readOnly", bool(state.readOnly)}};
    }

    Q_INVOKABLE void applicationAvailable()
    {
        QNetworkProxy::setApplicationProxy(QNetworkProxy(
            QNetworkProxy::HttpProxy,
            QStringLiteral("offline-test.sceneforge.invalid"),
            1));
        QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
        QCoreApplication::setApplicationName(QStringLiteral("ProjectUiTests"));
        QQuickStyle::setStyle(QStringLiteral("Basic"));
#ifdef Q_OS_WIN
        // offscreen 平台不会自动扫描 Windows 字体，使用本机字体验证中文界面。
        const auto chineseFont = QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/msyh.ttc"));
        if (QFileInfo::exists(chineseFont)) QFontDatabase::addApplicationFont(chineseFont);
#endif

        m_libraryDirectory = std::make_unique<QTemporaryDir>();
        if (!m_libraryDirectory->isValid()) {
            qFatal("无法创建界面测试资料库目录。");
        }
        // 界面回归与作品一样使用本轮临时配置，避免旧服务/资料库设置污染测试。
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_libraryDirectory->filePath("settings-user"));
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, m_libraryDirectory->filePath("settings-system"));
        QImage visualFixture(120, 70, QImage::Format_RGB32);
        visualFixture.fill(QColor("#C49A57"));
        if (!visualFixture.save(m_libraryDirectory->filePath("visual-fixture.png"))) qFatal("无法创建图片测试样例。");
        QFile audioFixture(m_libraryDirectory->filePath(QStringLiteral("audio-fixture.mp3")));
        if (!audioFixture.open(QIODevice::WriteOnly)
            || audioFixture.write("audio association fixture") < 0) {
            qFatal("无法创建声音素材测试样例。");
        }
        audioFixture.close();
        if (!writeSilentWave(m_libraryDirectory->filePath("dialogue-fixture.wav"))) qFatal("无法创建 PCM WAV 录音样例。");
        {
            QByteArray stereo; QDataStream output(&stereo, QIODevice::WriteOnly); output.setByteOrder(QDataStream::LittleEndian);
            constexpr quint32 dataBytes = 4800 * 4;
            output.writeRawData("RIFF", 4); output << quint32(36 + dataBytes); output.writeRawData("WAVEfmt ", 8);
            output << quint32(16) << quint16(1) << quint16(2) << quint32(48000) << quint32(192000) << quint16(4) << quint16(16);
            output.writeRawData("data", 4); output << dataBytes; stereo.append(QByteArray(dataBytes, '\0'));
            QFile file(m_libraryDirectory->filePath("stereo-fixture.wav"));
            if (!file.open(QIODevice::WriteOnly) || file.write(stereo) != stereo.size()) qFatal("无法创建双声道静音样例。");
        }
        if (!writeWaveFixture(m_libraryDirectory->filePath("float-wave.wav"), highResolutionWave(QByteArray(4800 * 4, '\0'), 32, true, true))
            || !writeWaveFixture(m_libraryDirectory->filePath("pcm24-wave.wav"), highResolutionWave(QByteArray(4800 * 3, '\0'), 24))
            || !writeWaveFixture(m_libraryDirectory->filePath("valid24-wave.wav"), highResolutionWave(QByteArray(4800 * 4, '\0'), 32, false, true, 24)))
            qFatal("无法创建高位深静音录音样例。");
        if (!writeSilentWave(m_libraryDirectory->filePath("long-wave-fixture.wav"), 1100000)) qFatal("无法创建长录音样例。");
        if (!writeSilentMp3(m_libraryDirectory->filePath("dialogue-fixture.mp3"))) qFatal("无法创建 MP3 静音样例。");
        QString videoError;
        if (!writeVideoFixture(m_libraryDirectory->filePath("timing-fixture.mp4"), &videoError)) qFatal("%s", qPrintable(videoError));
        if (!writeVideoFixture(m_libraryDirectory->filePath("rec709-fixture.mp4"), &videoError, true)) qFatal("%s", qPrintable(videoError));
        if (!writeMotionVideoFixture(m_libraryDirectory->filePath("motion-camera.mp4"), &videoError, false)
            || !writeMotionVideoFixture(m_libraryDirectory->filePath("motion-region.mp4"), &videoError, true)) qFatal("%s", qPrintable(videoError));
        for (int index = 1; index <= 5; ++index)
            if (!writePatternVideoFixture(m_libraryDirectory->filePath(QString("multicam-%1.mp4").arg(index)), &videoError, index))
                qFatal("%s", qPrintable(videoError));
        QFile subtitleFixture(m_libraryDirectory->filePath("timing-fixture.srt"));
        if (!subtitleFixture.open(QIODevice::WriteOnly)
            || subtitleFixture.write(QStringLiteral("1\n00:00:00,000 --> 00:00:00,800\n天亮后见。\n\n2\n00:00:02,000 --> 00:00:03,000\nBye\n").toUtf8()) < 0) qFatal("无法创建字幕样例。");
        subtitleFixture.close();

        m_controller = std::make_unique<sceneforge::project::ProjectController>();
        m_soundMixPreviewController = std::make_unique<sceneforge::media::SoundMixPreviewController>(m_controller.get());
        m_sequenceSourceController = std::make_unique<sceneforge::media::SequenceSourceController>(m_controller.get());
        m_sequenceFormatInspector = std::make_unique<sceneforge::media::SequenceFormatInspector>(m_controller.get());
        m_mediaCapabilityController = std::make_unique<sceneforge::media::MediaCapabilityController>(m_controller.get());
        m_videoProxyController = std::make_unique<sceneforge::media::VideoProxyController>(m_controller.get());
        m_sequencePreviewController = std::make_unique<sceneforge::media::SequencePreviewController>(m_controller.get());
        m_maskGeometryController = std::make_unique<sceneforge::project::MaskGeometryController>();
        m_sequenceEffectReferenceController = std::make_unique<sceneforge::media::SequenceEffectReferenceController>(m_controller.get());
        m_sequenceMotionController = std::make_unique<sceneforge::media::SequenceMotionController>(m_controller.get());
        m_soundAudioController = std::make_unique<sceneforge::media::SoundAudioController>(m_controller.get());
        m_dialogueAudioController = std::make_unique<sceneforge::media::DialogueAudioController>(m_controller.get());
        m_audioSignalCheckController = std::make_unique<sceneforge::media::AudioSignalCheckController>(m_controller.get());
        m_mediaTemporaryCleanupController = std::make_unique<sceneforge::media::MediaTemporaryCleanupController>(m_libraryDirectory->filePath("media-scratch"));
        m_speechGenerationController = std::make_unique<sceneforge::media::SpeechGenerationController>(m_controller.get());
        m_speechBatchController = std::make_unique<sceneforge::media::SpeechBatchController>(m_controller.get(), m_speechGenerationController.get());
        m_dialogueMediaCheckController = std::make_unique<sceneforge::media::DialogueMediaCheckController>(m_controller.get());
        m_dialogueMediaBatchController = std::make_unique<sceneforge::media::DialogueMediaBatchController>(m_controller.get());
        m_dialoguePreviewController = std::make_unique<sceneforge::media::DialoguePreviewController>(m_controller.get());
        m_removalBackend = std::make_unique<ProjectRemovalTestBackend>(m_libraryDirectory->filePath(QStringLiteral("simulated-trash")));
        m_removalController = std::make_unique<sceneforge::project::ProjectController>(nullptr,
            [this](const QString& path, QString* error) { return m_removalBackend->move(path, error); });
        m_documentImportController = std::make_unique<sceneforge::documents::DocumentImportController>(m_controller.get());
        m_documentExportController = std::make_unique<sceneforge::documents::DocumentExportController>(m_controller.get());
        auto slowExportWorker = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("DocumentExportTests"));
#ifdef Q_OS_WIN
        slowExportWorker += QStringLiteral(".exe");
#endif
        // 复用导出测试的受控慢进程，验证界面取消真实执行中的任务。
        m_slowDocumentExportController = std::make_unique<sceneforge::documents::DocumentExportController>(
            m_controller.get(), nullptr, slowExportWorker);
        // 界面测试使用进程内凭据，避免写入开发者的 Windows 凭据管理器。
        m_credentialStore = std::make_unique<ProjectUiTestCredentialStore>();
        m_aiSettingsController = std::make_unique<sceneforge::ai::AiSettingsController>(
            m_credentialStore.get());
        m_aiGenerationController = std::make_unique<sceneforge::ai::AiGenerationController>(
            m_controller.get(), m_aiSettingsController.get(), m_credentialStore.get());
        m_aiImageGenerationController = std::make_unique<sceneforge::ai::AiImageGenerationController>(
            m_controller.get(), m_aiSettingsController.get(), m_credentialStore.get());
        m_aiVideoGenerationController = std::make_unique<sceneforge::ai::AiVideoGenerationController>(
            m_controller.get(), m_aiSettingsController.get(), m_credentialStore.get());
        QString errorMessage;
        if (!m_controller->setLibraryRoot(m_libraryDirectory->path())) {
            errorMessage = m_controller->errorMessage();
            qFatal("无法初始化界面测试资料库：%s", qPrintable(errorMessage));
        }
    }

    Q_INVOKABLE void qmlEngineAvailable(QQmlEngine* engine)
    {
        engine->rootContext()->setContextProperty("accessibilityTestProbe", this);
        engine->rootContext()->setContextProperty("nativeFileDialogDriver", &m_nativeFileDialogDriver);
        engine->rootContext()->setContextProperty("nativeAccessibilityProbe", &m_nativeAccessibilityProbe);
        engine->rootContext()->setContextProperty("projectController", m_controller.get());
        engine->rootContext()->setContextProperty("dialogueAudioController", m_dialogueAudioController.get());
        engine->rootContext()->setContextProperty("audioSignalCheckController", m_audioSignalCheckController.get());
        engine->rootContext()->setContextProperty("mediaTemporaryCleanupController", m_mediaTemporaryCleanupController.get());
        engine->rootContext()->setContextProperty("speechGenerationController", m_speechGenerationController.get());
        engine->rootContext()->setContextProperty("speechBatchController", m_speechBatchController.get());
        engine->rootContext()->setContextProperty("dialogueMediaCheckController", m_dialogueMediaCheckController.get());
        engine->rootContext()->setContextProperty("dialogueMediaBatchController", m_dialogueMediaBatchController.get());
        engine->rootContext()->setContextProperty("dialoguePreviewController", m_dialoguePreviewController.get());
        engine->addImageProvider("dialogue-preview", new sceneforge::media::PreviewImageProvider(m_dialoguePreviewController->frames()));
        engine->rootContext()->setContextProperty("localVideoTimingFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("timing-fixture.mp4")));
        engine->rootContext()->setContextProperty("localRec709VideoFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("rec709-fixture.mp4")));
        engine->rootContext()->setContextProperty("localMotionCameraFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("motion-camera.mp4")));
        engine->rootContext()->setContextProperty("localMotionRegionFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("motion-region.mp4")));
        QVariantList multicamFixtures;
        for (int index = 1; index <= 5; ++index)
            multicamFixtures.append(QUrl::fromLocalFile(m_libraryDirectory->filePath(QString("multicam-%1.mp4").arg(index))));
        engine->rootContext()->setContextProperty("localMulticamVideoFixtures", multicamFixtures);
        engine->rootContext()->setContextProperty("localSubtitleTimingFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("timing-fixture.srt")));
        engine->rootContext()->setContextProperty("soundMixPreviewController", m_soundMixPreviewController.get());
        engine->rootContext()->setContextProperty("sequenceSourceController", m_sequenceSourceController.get());
        engine->rootContext()->setContextProperty("sequenceFormatInspector", m_sequenceFormatInspector.get());
        engine->rootContext()->setContextProperty("mediaCapabilityController", m_mediaCapabilityController.get());
        engine->rootContext()->setContextProperty("videoProxyController", m_videoProxyController.get());
        engine->rootContext()->setContextProperty("sequencePreviewController", m_sequencePreviewController.get());
        engine->rootContext()->setContextProperty("maskGeometryController", m_maskGeometryController.get());
        engine->rootContext()->setContextProperty("sequenceEffectReferenceController", m_sequenceEffectReferenceController.get());
        engine->rootContext()->setContextProperty("sequenceMotionController", m_sequenceMotionController.get());
        engine->addImageProvider("sequence-preview", new sceneforge::media::PreviewImageProvider(m_sequencePreviewController->frames()));
        engine->addImageProvider("sequence-scopes", new sceneforge::media::DisplayScopesImageProvider(m_sequencePreviewController->scopes()->images()));
        engine->rootContext()->setContextProperty("sequencePlaybackAvailable", QFileInfo::exists(QDir(QCoreApplication::applicationDirPath()).filePath("sequence-video/SceneForgePictureWorker.exe")));
        engine->rootContext()->setContextProperty("sequenceProbeAvailable", QFileInfo::exists(QDir(QCoreApplication::applicationDirPath()).filePath("media-probe/SceneForgeMediaProbeWorker.exe")));
        engine->addImageProvider("sound-mix-preview", new sceneforge::media::PreviewImageProvider(m_soundMixPreviewController->frames()));
        engine->rootContext()->setContextProperty("soundAudioController", m_soundAudioController.get());
        engine->rootContext()->setContextProperty("localWaveFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("dialogue-fixture.wav")));
        engine->rootContext()->setContextProperty("localStereoWaveFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("stereo-fixture.wav")));
        engine->rootContext()->setContextProperty("floatWaveFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("float-wave.wav")));
        engine->rootContext()->setContextProperty("pcm24WaveFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("pcm24-wave.wav")));
        engine->rootContext()->setContextProperty("valid24WaveFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("valid24-wave.wav")));
        engine->rootContext()->setContextProperty("localMp3Fixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("dialogue-fixture.mp3")));
        engine->rootContext()->setContextProperty("longWaveFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("long-wave-fixture.wav")));
        engine->rootContext()->setContextProperty("removalTestController", m_removalController.get());
        engine->rootContext()->setContextProperty("removalTestBackend", m_removalBackend.get());
        engine->rootContext()->setContextProperty("documentImportController", m_documentImportController.get());
        engine->rootContext()->setContextProperty("documentExportController", m_documentExportController.get());
        engine->rootContext()->setContextProperty("slowDocumentExportController", m_slowDocumentExportController.get());
        engine->rootContext()->setContextProperty("documentExportDirectory", m_libraryDirectory->path());
        engine->rootContext()->setContextProperty("visualImageFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath("visual-fixture.png")));
        engine->rootContext()->setContextProperty("localAudioFixture", QUrl::fromLocalFile(m_libraryDirectory->filePath(QStringLiteral("audio-fixture.mp3"))));
        engine->rootContext()->setContextProperty("documentImportFixture", QUrl::fromLocalFile(
            QString::fromUtf8(QUICK_TEST_SOURCE_DIR) + QStringLiteral("/../../prototypes/document-format-probe/fixtures/docx/representative.docx")));
        engine->rootContext()->setContextProperty("fountainImportFixture", QUrl::fromLocalFile(
            QString::fromUtf8(QUICK_TEST_SOURCE_DIR) + QStringLiteral("/../../prototypes/document-format-probe/fixtures/fountain/representative.fountain")));
        engine->rootContext()->setContextProperty("documentImportScreenshotPath",
            QCoreApplication::applicationDirPath() + QStringLiteral("/import-review.png"));
        engine->rootContext()->setContextProperty("aiSettingsController",
                                                  m_aiSettingsController.get());
        engine->rootContext()->setContextProperty("aiGenerationController",
                                                  m_aiGenerationController.get());
        engine->rootContext()->setContextProperty("aiImageGenerationController",
                                                  m_aiImageGenerationController.get());
        engine->rootContext()->setContextProperty("aiVideoGenerationController",
                                                  m_aiVideoGenerationController.get());
    }

private:
    NativeFileDialogDriver m_nativeFileDialogDriver;
    NativeAccessibilityProbe m_nativeAccessibilityProbe;
    std::unique_ptr<QTemporaryDir> m_libraryDirectory;
    std::unique_ptr<sceneforge::project::ProjectController> m_controller;
    std::unique_ptr<sceneforge::media::SoundAudioController> m_soundAudioController;
    std::unique_ptr<sceneforge::media::SoundMixPreviewController> m_soundMixPreviewController;
    std::unique_ptr<sceneforge::media::SequenceSourceController> m_sequenceSourceController;
    std::unique_ptr<sceneforge::media::SequenceFormatInspector> m_sequenceFormatInspector;
    std::unique_ptr<sceneforge::media::MediaCapabilityController> m_mediaCapabilityController;
    std::unique_ptr<sceneforge::media::VideoProxyController> m_videoProxyController;
    std::unique_ptr<sceneforge::media::SequencePreviewController> m_sequencePreviewController;
    std::unique_ptr<sceneforge::project::MaskGeometryController> m_maskGeometryController;
    std::unique_ptr<sceneforge::media::SequenceEffectReferenceController> m_sequenceEffectReferenceController;
    std::unique_ptr<sceneforge::media::SequenceMotionController> m_sequenceMotionController;
    std::unique_ptr<sceneforge::media::DialogueAudioController> m_dialogueAudioController;
    std::unique_ptr<sceneforge::media::SpeechGenerationController> m_speechGenerationController;
    std::unique_ptr<sceneforge::media::AudioSignalCheckController> m_audioSignalCheckController;
    std::unique_ptr<sceneforge::media::MediaTemporaryCleanupController> m_mediaTemporaryCleanupController;
    std::unique_ptr<sceneforge::media::SpeechBatchController> m_speechBatchController;
    std::unique_ptr<sceneforge::media::DialoguePreviewController> m_dialoguePreviewController;
    std::unique_ptr<sceneforge::media::DialogueMediaBatchController> m_dialogueMediaBatchController;
    std::unique_ptr<sceneforge::media::DialogueMediaCheckController> m_dialogueMediaCheckController;
    std::unique_ptr<ProjectRemovalTestBackend> m_removalBackend;
    std::unique_ptr<sceneforge::project::ProjectController> m_removalController;
    std::unique_ptr<sceneforge::documents::DocumentImportController> m_documentImportController;
    std::unique_ptr<sceneforge::documents::DocumentExportController> m_documentExportController;
    std::unique_ptr<sceneforge::documents::DocumentExportController> m_slowDocumentExportController;
    std::unique_ptr<ProjectUiTestCredentialStore> m_credentialStore;
    std::unique_ptr<sceneforge::ai::AiSettingsController> m_aiSettingsController;
    std::unique_ptr<sceneforge::ai::AiGenerationController> m_aiGenerationController;
    std::unique_ptr<sceneforge::ai::AiImageGenerationController> m_aiImageGenerationController;
    std::unique_ptr<sceneforge::ai::AiVideoGenerationController> m_aiVideoGenerationController;
};

QUICK_TEST_MAIN_WITH_SETUP(SceneForgeProjectUi, ProjectUiTestSetup)

#include "projectuitests.moc"
