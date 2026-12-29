#include "../src/ai/aiimagegenerationcontroller.h"
#include "../src/ai/aisettingscontroller.h"
#include "../src/ai/aicredentialstore.h"
#include "../src/ai/aiserviceprofile.h"
#include "../src/project/projectcontroller.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QEventLoop>
#include <QHash>
#include <QImage>
#include <QPointer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

#include <iostream>
#include <stdexcept>
#include <cstring>

namespace {

void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

class MemoryCredentialStore final : public sceneforge::ai::AiCredentialStore {
public:
    bool store(const QString& id, const QString& secret, QString*) override
    { values.insert(id, secret); return true; }
    bool retrieve(const QString& id, QString* secret, QString*) const override
    {
        const auto found = values.constFind(id);
        if (found == values.cend()) return false;
        *secret = *found;
        return true;
    }
    bool remove(const QString& id, QString*) override { return values.remove(id) > 0; }
    bool contains(const QString& id) const override { return values.contains(id); }
    QHash<QString, QString> values;
};

QByteArray pngBytes(const QColor& color)
{
    QImage image(24, 18, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    require(image.save(&buffer, "PNG"), QStringLiteral("无法建立图片响应样例。"));
    return bytes;
}

class MockImageServer final : public QObject {
    Q_OBJECT
public:
    explicit MockImageServer(QByteArray responseBody = {}, int status = 200, bool hold = false)
        : body(std::move(responseBody)), statusCode(status), held(hold)
    {
        connect(&server, &QTcpServer::newConnection, this, [this] {
            socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this] {
                request.append(socket->readAll());
                const qsizetype headerEnd = request.indexOf("\r\n\r\n");
                if (headerEnd < 0) return;
                const QByteArray header = request.left(headerEnd);
                const qsizetype contentLengthIndex = header.toLower().indexOf("content-length:");
                qsizetype contentLength = 0;
                if (contentLengthIndex >= 0) {
                    const qsizetype valueStart = contentLengthIndex + qsizetype(strlen("content-length:"));
                    const qsizetype lineEnd = header.indexOf("\r\n", valueStart);
                    contentLength = header.mid(valueStart, lineEnd < 0 ? -1 : lineEnd - valueStart).trimmed().toLongLong();
                }
                if (!captured && request.size() >= headerEnd + 4 + contentLength) {
                    captured = true;
                    emit requestCaptured();
                    if (!held) respond();
                }
            });
        });
        require(server.listen(QHostAddress::LocalHost, 0), QStringLiteral("无法启动模拟图片服务。"));
        if (body.isEmpty()) body = QJsonDocument(QJsonObject{
            {QStringLiteral("data"), QJsonArray{
                QJsonObject{{QStringLiteral("b64_json"), QString::fromLatin1(pngBytes(Qt::red).toBase64())}},
                QJsonObject{{QStringLiteral("b64_json"), QString::fromLatin1(pngBytes(Qt::green).toBase64())}}
            }},
            {QStringLiteral("usage"), QJsonObject{{QStringLiteral("total_tokens"), 17}}}
        }).toJson(QJsonDocument::Compact);
    }

    QUrl endpoint() const
    {
        QUrl url;
        url.setScheme(QStringLiteral("http"));
        url.setHost(QStringLiteral("127.0.0.1"));
        url.setPort(server.serverPort());
        url.setPath(QStringLiteral("/v1"));
        return url;
    }
    QByteArray receivedRequest() const { return request; }
    void release() { if (captured) respond(); }

signals:
    void requestCaptured();

private:
    void respond()
    {
        if (responded || !socket) return;
        responded = true;
        const QByteArray reason = statusCode == 200 ? QByteArray("OK") : QByteArray("Server Error");
        socket->write("HTTP/1.1 " + QByteArray::number(statusCode) + " " + reason
                      + "\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                      + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        socket->flush();
        socket->disconnectFromHost();
    }

    QTcpServer server;
    QPointer<QTcpSocket> socket;
    QByteArray body;
    QByteArray request;
    int statusCode = 200;
    bool held = false;
    bool captured = false;
    bool responded = false;
};

QString createImageProfile(sceneforge::ai::AiSettingsController& settings,
                           MemoryCredentialStore& credentials,
                           const QUrl& endpoint)
{
    sceneforge::ai::AiServiceProfile profile;
    profile.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    profile.name = QStringLiteral("测试图片服务");
    profile.capability = QStringLiteral("image");
    profile.protocol = QStringLiteral("openai_compatible");
    profile.endpoint = endpoint.toString();
    profile.model = QStringLiteral("image-test-model");
    profile.dataHandlingNote = QStringLiteral("测试数据只发送至本机模拟服务。");
    const QString id = settings.upsertProfile(profile.toVariantMap(false));
    require(!id.isEmpty(), settings.errorMessage());
    require(settings.saveCredential(id, QStringLiteral("local-test-secret")), settings.errorMessage());
    return id;
}

QVariantMap taskById(sceneforge::project::ProjectController& project, const QString& id)
{
    return project.aiTask(id);
}

QVariantMap waitForTerminalTask(sceneforge::project::ProjectController& project,
                                const QString& taskId)
{
    const auto terminal = [&] {
        const QString status = taskById(project, taskId).value(QStringLiteral("status")).toString();
        return status == QStringLiteral("succeeded") || status == QStringLiteral("failed")
            || status == QStringLiteral("cancelled");
    };
    if (!terminal()) {
        QEventLoop loop;
        QObject::connect(&project, &sceneforge::project::ProjectController::aiGenerationTasksChanged,
                         &loop, [&] { if (terminal()) loop.quit(); });
        QTimer::singleShot(6000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return taskById(project, taskId);
}

void verifyImageGenerationFlow()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建图片生成测试目录。"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temporary.path());

    MockImageServer successServer;
    MemoryCredentialStore credentials;
    sceneforge::ai::AiSettingsController settings(&credentials);
    const QString profileId = createImageProfile(settings, credentials, successServer.endpoint());
    require(settings.setDefaultService(QStringLiteral("image"), profileId), settings.errorMessage());

    sceneforge::project::ProjectController project;
    require(project.setLibraryRoot(QDir(temporary.path()).filePath(QStringLiteral("library"))), project.errorMessage());
    require(project.createProject(QStringLiteral("图片生成测试"), {}), project.errorMessage());
    require(project.createScene(), project.errorMessage());
    const QString sceneId = project.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(project.createVisualReference(sceneId), project.errorMessage());
    const QString referenceId = project.visualReferences().first().toMap().value(QStringLiteral("id")).toString();
    const QString blockId = project.scriptBlocks().first().toMap().value(QStringLiteral("id")).toString();
    require(project.setScriptBlockScene(blockId, sceneId)
                && project.updateScriptBlock(blockId, QStringLiteral("action"),
                    QStringLiteral("林澈在雨后的码头停下，回头望向灯塔。")),
            project.errorMessage());
    require(project.createShot(sceneId), project.errorMessage());
    const QString shotId = project.shots().first().toMap().value(QStringLiteral("id")).toString();
    require(project.setShotScriptBlock(shotId, blockId, true)
                && project.setVisualReferenceShot(referenceId, shotId, true),
            project.errorMessage());
    const QVariantMap scriptContext = project.visualGenerationSnapshot(referenceId, {
        {QStringLiteral("includeDescription"), true}, {QStringLiteral("includeScene"), true},
        {QStringLiteral("includeShots"), true}, {QStringLiteral("includeScript"), true},
        {QStringLiteral("includeBible"), false}, {QStringLiteral("assetIds"), QStringList{}}
    });
    require(scriptContext.value(QStringLiteral("valid")).toBool()
                && scriptContext.value(QStringLiteral("selectedContext")).toMap()
                       .value(QStringLiteral("scriptBlocks")).toList().first().toMap()
                       .value(QStringLiteral("text")).toString().contains(QStringLiteral("林澈")),
            QStringLiteral("图片生成上下文没有准确采集关联镜头的剧本段落。"));

    const QByteArray originalBytes = pngBytes(Qt::blue);
    const QString originalFile = temporary.filePath(QStringLiteral("original.png"));
    QFile original(originalFile);
    require(original.open(QIODevice::WriteOnly) && original.write(originalBytes) == originalBytes.size(),
            QStringLiteral("无法建立参考图样例。"));
    original.close();
    require(project.importVisualImage(project.visualReferenceSnapshot(referenceId),
            QUrl::fromLocalFile(originalFile), {}), project.errorMessage());
    QVariantMap baseline = project.visualReferenceSnapshot(referenceId);
    const QString originalId = baseline.value(QStringLiteral("reference")).toMap()
                                   .value(QStringLiteral("assets")).toList().first().toMap()
                                   .value(QStringLiteral("id")).toString();
    require(project.updateVisualImage(baseline, originalId,
            {{QStringLiteral("status"), QStringLiteral("accepted")}}), project.errorMessage());

    sceneforge::ai::AiImageGenerationController generation(&project, &settings, &credentials);
    const QVariantMap options{{QStringLiteral("includeDescription"), true},
                              {QStringLiteral("includeScene"), true},
                              {QStringLiteral("includeShots"), false},
                              {QStringLiteral("includeScript"), false},
                              {QStringLiteral("includeBible"), false},
                              {QStringLiteral("assetIds"), QStringList{}}};
    QString taskId = generation.prepareTask(referenceId, QStringLiteral("夜色中的港口，主角回头望向灯塔。"),
                                            profileId, QStringLiteral("1024x1536"), 2, options);
    require(!taskId.isEmpty(), generation.errorMessage());
    require(taskById(project, taskId).value(QStringLiteral("status")) == QStringLiteral("awaiting_confirmation")
                && successServer.receivedRequest().isEmpty(), QStringLiteral("预览阶段意外发送了图片请求。"));
    require(generation.submitPreparedTask(taskId), generation.errorMessage());
    QVariantMap task = waitForTerminalTask(project, taskId);
    require(task.value(QStringLiteral("status")) == QStringLiteral("succeeded"),
            task.value(QStringLiteral("errorMessage")).toString());
    const QByteArray request = successServer.receivedRequest();
    require(request.startsWith("POST /v1/images/generations ")
                && request.contains("Bearer local-test-secret")
                && request.contains("夜色中的港口") && request.contains("1024x1536")
                && request.contains("b64_json"), QStringLiteral("图片生成请求路径或正文不符合协议。"));
    const QVariantList assets = project.visualReferenceSnapshot(referenceId).value(QStringLiteral("reference"))
                                    .toMap().value(QStringLiteral("assets")).toList();
    require(assets.size() == 3, QStringLiteral("服务返回的 2 张候选没有全部保存。"));
    const QVariantMap generated = assets.last().toMap();
    require(generated.value(QStringLiteral("status")) == QStringLiteral("candidate")
                && generated.value(QStringLiteral("rightsStatus")) == QStringLiteral("unknown")
                && generated.value(QStringLiteral("generationTaskId")) == taskId
                && generated.value(QStringLiteral("service")).toString().contains("image-test-model")
                && !project.visualImageUrl(referenceId, generated.value(QStringLiteral("id")).toString()).isEmpty()
                && task.value(QStringLiteral("usage")).toMap().value(QStringLiteral("total_tokens")).toInt() == 17,
            QStringLiteral("候选图片来源、授权状态、存储或用量信息缺失。"));
    require(project.visualReferenceSnapshot(referenceId).value(QStringLiteral("reference"))
                .toMap().value(QStringLiteral("assets")).toList().first().toMap()
                .value(QStringLiteral("status")) == QStringLiteral("accepted"),
            QStringLiteral("生成候选覆盖了原采用图片。"));
    baseline = project.visualReferenceSnapshot(referenceId);
    const QString generatedId = generated.value(QStringLiteral("id")).toString();
    require(project.adoptVisualImage(baseline, generatedId), project.errorMessage());
    const QVariantList adoptedAssets = project.visualReferenceSnapshot(referenceId).value(QStringLiteral("reference"))
                                           .toMap().value(QStringLiteral("assets")).toList();
    require(adoptedAssets.first().toMap().value(QStringLiteral("status")) == QStringLiteral("archived")
                && adoptedAssets.last().toMap().value(QStringLiteral("status")) == QStringLiteral("accepted"),
            QStringLiteral("采用新图未保留并归档原图片。"));
    const QString rejectedCandidateId = adoptedAssets.at(1).toMap().value(QStringLiteral("id")).toString();
    require(project.updateVisualImage(project.visualReferenceSnapshot(referenceId), rejectedCandidateId,
                {{QStringLiteral("status"), QStringLiteral("rejected")}}), project.errorMessage());
    const QVariantList afterReject = project.visualReferenceSnapshot(referenceId).value(QStringLiteral("reference"))
                                         .toMap().value(QStringLiteral("assets")).toList();
    require(afterReject.size() == 3
                && afterReject.first().toMap().value(QStringLiteral("status")) == QStringLiteral("archived")
                && afterReject.last().toMap().value(QStringLiteral("status")) == QStringLiteral("accepted")
                && afterReject.at(1).toMap().value(QStringLiteral("status")) == QStringLiteral("rejected"),
            QStringLiteral("拒绝候选误删或改动了已采用图片。"));

    const QByteArray oneImageResponse = QJsonDocument(QJsonObject{
        {QStringLiteral("data"), QJsonArray{
            QJsonObject{{QStringLiteral("b64_json"), QString::fromLatin1(pngBytes(Qt::yellow).toBase64())}}
        }}
    }).toJson(QJsonDocument::Compact);
    MockImageServer editServer(oneImageResponse);
    const QString editProfile = createImageProfile(settings, credentials, editServer.endpoint());
    const QString editTask = generation.prepareTask(referenceId, QStringLiteral("保留构图，将灯光改为清晨。"),
        editProfile, QStringLiteral("1024x1024"), 1,
        {{QStringLiteral("includeDescription"), true}, {QStringLiteral("includeScene"), true},
         {QStringLiteral("includeShots"), false}, {QStringLiteral("includeScript"), false},
         {QStringLiteral("includeBible"), false},
         {QStringLiteral("assetIds"), QStringList{generatedId}}});
    require(!editTask.isEmpty(), generation.errorMessage());
    require(generation.submitPreparedTask(editTask), generation.errorMessage());
    const QVariantMap edited = waitForTerminalTask(project, editTask);
    require(edited.value(QStringLiteral("status")) == QStringLiteral("succeeded")
                && editServer.receivedRequest().startsWith("POST /v1/images/edits ")
                && editServer.receivedRequest().contains("name=\"image[]\"")
                && editServer.receivedRequest().contains("保留构图")
                && project.visualReferenceSnapshot(referenceId).value(QStringLiteral("reference"))
                    .toMap().value(QStringLiteral("assets")).toList().size() == 4,
            QStringLiteral("参考图编辑请求没有使用 multipart，或候选未保存。"));

    const QString projectPath = project.currentProjectPath();
    project.retrySave();
    if (project.saveStatus() != QStringLiteral("saved")) {
        QEventLoop saveWait;
        QObject::connect(&project, &sceneforge::project::ProjectController::saveStatusChanged,
                         &saveWait, [&] {
            if (project.saveStatus() == QStringLiteral("saved")
                || project.saveStatus() == QStringLiteral("failed")) saveWait.quit();
        });
        QTimer::singleShot(5000, &saveWait, &QEventLoop::quit);
        saveWait.exec();
    }
    require(project.saveStatus() == QStringLiteral("saved")
                && project.closeProject() && project.openProject(projectPath),
            project.errorMessage());
    require(project.visualReferenceSnapshot(referenceId).value(QStringLiteral("reference"))
                .toMap().value(QStringLiteral("assets")).toList().size() == 4
                && project.aiTask(editTask).value(QStringLiteral("status")) == QStringLiteral("succeeded")
                && !project.visualImageUrl(referenceId, generatedId).isEmpty(),
            QStringLiteral("重开作品后图片候选、AI 任务或媒体文件丢失。"));
}

void verifyStaleResponseCancellationAndProtocolRejection()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建图片保护测试目录。"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temporary.path());

    MockImageServer heldServer({}, 200, true);
    MemoryCredentialStore credentials;
    sceneforge::ai::AiSettingsController settings(&credentials);
    const QString profileId = createImageProfile(settings, credentials, heldServer.endpoint());
    sceneforge::project::ProjectController project;
    require(project.setLibraryRoot(QDir(temporary.path()).filePath(QStringLiteral("library"))), project.errorMessage());
    require(project.createProject(QStringLiteral("迟到响应测试"), {}) && project.createScene(), project.errorMessage());
    const QString sceneId = project.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(project.createVisualReference(sceneId), project.errorMessage());
    const QString refId = project.visualReferences().first().toMap().value(QStringLiteral("id")).toString();
    sceneforge::ai::AiImageGenerationController generation(&project, &settings, &credentials);
    const QVariantMap options{{QStringLiteral("includeDescription"), true},
        {QStringLiteral("includeScene"), false}, {QStringLiteral("includeShots"), false},
        {QStringLiteral("includeScript"), false},
        {QStringLiteral("includeBible"), false}, {QStringLiteral("assetIds"), QStringList{}}};
    const auto makeTask = [&] {
        const QString id = generation.prepareTask(refId, QStringLiteral("生成测试候选图"), profileId,
            QStringLiteral("1024x1024"), 1, options);
        require(!id.isEmpty(), generation.errorMessage());
        return id;
    };

    QString taskId = makeTask();
    QEventLoop captured;
    QObject::connect(&heldServer, &MockImageServer::requestCaptured, &captured, &QEventLoop::quit);
    require(generation.submitPreparedTask(taskId), generation.errorMessage());
    QTimer::singleShot(5000, &captured, &QEventLoop::quit);
    captured.exec();
    require(heldServer.receivedRequest().startsWith("POST /v1/images/generations "),
            QStringLiteral("模拟服务没有收到图像请求。"));
    const QString activePath = project.currentProjectPath();
    require(project.aiGenerationBusy() && !project.closeProject() && !project.openProject(activePath)
                && project.currentProjectPath() == activePath,
            QStringLiteral("图片请求运行期间允许关闭或重新打开作品。"));
    require(project.updateVisualReference(refId, QStringLiteral("更新后的参考标题"),
            QStringLiteral("修改了上游描述"), QStringLiteral("composition")), project.errorMessage());
    heldServer.release();
    const QVariantMap stale = waitForTerminalTask(project, taskId);
    require(!project.aiGenerationBusy(), QStringLiteral("图片失败后未解除作品切换保护。"));
    require(stale.value(QStringLiteral("status")) == QStringLiteral("failed")
                && project.visualReferenceSnapshot(refId).value(QStringLiteral("reference"))
                       .toMap().value(QStringLiteral("assets")).toList().isEmpty(),
            QStringLiteral("已过期上下文的迟到响应仍写入候选。"));

    MockImageServer cancellationServer({}, 200, true);
    const QString cancelProfile = createImageProfile(settings, credentials, cancellationServer.endpoint());
    sceneforge::ai::AiImageGenerationController cancelGeneration(&project, &settings, &credentials);
    taskId = cancelGeneration.prepareTask(refId, QStringLiteral("取消测试"), cancelProfile,
        QStringLiteral("1024x1024"), 1, options);
    require(!taskId.isEmpty(), cancelGeneration.errorMessage());
    QEventLoop cancelCaptured;
    QObject::connect(&cancellationServer, &MockImageServer::requestCaptured,
                     &cancelCaptured, &QEventLoop::quit);
    require(cancelGeneration.submitPreparedTask(taskId), cancelGeneration.errorMessage());
    QTimer::singleShot(5000, &cancelCaptured, &QEventLoop::quit);
    cancelCaptured.exec();
    require(cancelGeneration.cancelTask(taskId), cancelGeneration.errorMessage());
    QEventLoop settle;
    QTimer::singleShot(150, &settle, &QEventLoop::quit);
    settle.exec();
    require(!project.aiGenerationBusy(), QStringLiteral("图片取消后未解除作品切换保护。"));
    require(taskById(project, taskId).value(QStringLiteral("status")) == QStringLiteral("cancelled")
                && project.visualReferenceSnapshot(refId).value(QStringLiteral("reference"))
                       .toMap().value(QStringLiteral("assets")).toList().isEmpty(),
            QStringLiteral("取消任务后仍保存了图片候选。"));

    MockImageServer failureServer({}, 503);
    const QString failureProfile = createImageProfile(settings, credentials, failureServer.endpoint());
    taskId = cancelGeneration.prepareTask(refId, QStringLiteral("服务错误后的重试"), failureProfile,
        QStringLiteral("1024x1024"), 1, options);
    require(!taskId.isEmpty() && cancelGeneration.submitPreparedTask(taskId), cancelGeneration.errorMessage());
    const QVariantMap failed = waitForTerminalTask(project, taskId);
    require(failed.value(QStringLiteral("status")) == QStringLiteral("failed")
                && failed.value(QStringLiteral("errorCategory")) == QStringLiteral("service_error"),
            QStringLiteral("服务端错误没有作为失败任务记录。"));
    const QString retryId = cancelGeneration.prepareRetry(taskId);
    require(!retryId.isEmpty()
                && taskById(project, retryId).value(QStringLiteral("status")) == QStringLiteral("awaiting_confirmation")
                && failureServer.receivedRequest().startsWith("POST /v1/images/generations "),
            QStringLiteral("失败后重试没有创建待确认的新任务。"));
    require(cancelGeneration.cancelTask(retryId), cancelGeneration.errorMessage());

    sceneforge::ai::AiServiceProfile external;
    external.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    external.name = QStringLiteral("未授权图片服务");
    external.capability = QStringLiteral("image");
    external.protocol = QStringLiteral("openai_compatible");
    external.endpoint = QStringLiteral("https://images.example.invalid/v1");
    external.model = QStringLiteral("image-model");
    const QString externalId = settings.upsertProfile(external.toVariantMap(false));
    require(!externalId.isEmpty() && settings.saveCredential(externalId, QStringLiteral("secret")),
            settings.errorMessage());
    require(cancelGeneration.prepareTask(refId, QStringLiteral("未授权服务不能发送"), externalId,
            QStringLiteral("1024x1024"), 1, options).isEmpty(),
            QStringLiteral("未授权的外部图片服务仍允许创建请求。"));

    MockImageServer urlServer(QJsonDocument(QJsonObject{{QStringLiteral("data"), QJsonArray{
        QJsonObject{{QStringLiteral("url"), QStringLiteral("https://remote.invalid/image.png")}}
    }}}).toJson(QJsonDocument::Compact));
    const QString urlProfile = createImageProfile(settings, credentials, urlServer.endpoint());
    taskId = cancelGeneration.prepareTask(refId, QStringLiteral("拒绝远程 URL 候选"), urlProfile,
        QStringLiteral("1024x1024"), 1, options);
    require(!taskId.isEmpty() && cancelGeneration.submitPreparedTask(taskId), cancelGeneration.errorMessage());
    const QVariantMap unsupported = waitForTerminalTask(project, taskId);
    require(unsupported.value(QStringLiteral("status")) == QStringLiteral("failed")
                && unsupported.value(QStringLiteral("errorCategory")) == QStringLiteral("unsupported_response")
                && project.visualReferenceSnapshot(refId).value(QStringLiteral("reference"))
                       .toMap().value(QStringLiteral("assets")).toList().isEmpty(),
            QStringLiteral("返回 URL 时自动下载或保存了远程图片。"));
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("AiImageGenerationTests"));
    try {
        verifyImageGenerationFlow();
        verifyStaleResponseCancellationAndProtocolRejection();
        std::cout << "PASS: image generation preview, storage, adoption, image edits, stale-response and cancellation safety\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}

#include "aiimagegenerationtests.moc"
