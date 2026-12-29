#include "../src/ai/aitextserviceadapter.h"
#include "../src/ai/aisettingscontroller.h"
#include "../src/ai/aigenerationcontroller.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/aibibleupdatecandidateapplier.h"
#include "../src/project/scriptcandidatecodec.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QTemporaryDir>
#include <QUuid>

#include <iostream>
#include <functional>
#include <stdexcept>

namespace {

void require(bool condition, const QString& message)
{
    if (!condition) {
        throw std::runtime_error(message.toStdString());
    }
}

void waitUntil(const std::function<bool()>& done)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < 10000) {
        QEventLoop wait;
        QTimer::singleShot(5, &wait, &QEventLoop::quit);
        wait.exec();
    }
    require(done(), QStringLiteral("等待本机 AI 测试任务超时。"));
}

void executeProjectSql(const QString& projectPath, const QString& sql)
{
    const auto connection = QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool succeeded = false;
    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        database.setDatabaseName(QDir(projectPath).filePath(QStringLiteral("project.sqlite")));
        if (database.open()) {
            QSqlQuery query(database);
            succeeded = query.exec(sql);
            query.finish();
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    require(succeeded, QStringLiteral("无法设置候选保存失败测试条件。"));
}

QString bibleFingerprintFromMap(const QVariantMap& values)
{
    sceneforge::project::BibleItemDraft item;
    item.id = values.value(QStringLiteral("id")).toString();
    item.itemType = values.value(QStringLiteral("itemType")).toString();
    item.name = values.value(QStringLiteral("name")).toString();
    item.description = values.value(QStringLiteral("description")).toString();
    item.contentStatus = values.value(QStringLiteral("contentStatus")).toString();
    item.certaintyStatus = values.value(QStringLiteral("certaintyStatus")).toString();
    item.details = values.value(QStringLiteral("details")).toMap();
    return sceneforge::project::AiBibleUpdateCandidateApplier::fingerprint(item);
}

class MemoryCredentialStore final : public sceneforge::ai::AiCredentialStore {
public:
    bool store(const QString& profileId, const QString& secret, QString*) override
    {
        m_values.insert(profileId, secret);
        return true;
    }
    bool retrieve(const QString& profileId, QString* secret, QString*) const override
    {
        const auto found = m_values.constFind(profileId);
        if (found == m_values.cend()) {
            return false;
        }
        *secret = *found;
        return true;
    }
    bool remove(const QString& profileId, QString*) override
    {
        return m_values.remove(profileId) > 0;
    }
    bool contains(const QString& profileId) const override
    {
        return m_values.contains(profileId);
    }

private:
    QHash<QString, QString> m_values;
};

class MockHttpServer final : public QObject {
    Q_OBJECT

public:
    MockHttpServer(int statusCode, QByteArray responseBody, bool holdResponse = false,
                   bool chunkedResponse = false, bool completeResponse = true)
        : m_statusCode(statusCode),
          m_responseBody(std::move(responseBody)),
          m_holdResponse(holdResponse),
          m_chunkedResponse(chunkedResponse),
          m_completeResponse(completeResponse)
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            m_socket = m_server.nextPendingConnection();
            connect(m_socket, &QTcpSocket::readyRead, this, [this] {
                m_request.append(m_socket->readAll());
                captureCompleteRequest();
            });
        });
        require(m_server.listen(QHostAddress::LocalHost, 0),
                QStringLiteral("无法启动本机模拟 HTTP 服务。"));
    }

    QUrl endpoint() const
    {
        QUrl url;
        url.setScheme(QStringLiteral("http"));
        url.setHost(QStringLiteral("127.0.0.1"));
        url.setPort(m_server.serverPort());
        url.setPath(QStringLiteral("/v1"));
        return url;
    }

    QByteArray request() const
    {
        return m_request;
    }

    void setResponseBody(QByteArray responseBody)
    {
        if (!m_requestCaptured) {
            m_responseBody = std::move(responseBody);
        }
    }

    void release() { if (m_requestCaptured) sendResponse(); }
    bool captured() const { return m_requestCaptured; }

signals:
    void requestCaptured();

private:
    void captureCompleteRequest()
    {
        const qsizetype headerEnd = m_request.indexOf("\r\n\r\n");
        if (headerEnd < 0) {
            return;
        }

        const QByteArray headers = m_request.left(headerEnd);
        const QRegularExpression contentLengthPattern(
            QStringLiteral("(?:^|\\r\\n)Content-Length:\\s*(\\d+)"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch match = contentLengthPattern.match(
            QString::fromLatin1(headers));
        if (!match.hasMatch()) {
            return;
        }
        const qsizetype expectedLength = match.captured(1).toLongLong();
        if (m_request.size() < headerEnd + 4 + expectedLength || m_requestCaptured) {
            return;
        }

        m_requestCaptured = true;
        emit requestCaptured();
        if (!m_holdResponse) {
            sendResponse();
        }
    }

    void sendResponse()
    {
        if (!m_socket || m_responseSent) {
            return;
        }
        m_responseSent = true;
        const QByteArray reason = m_statusCode == 200 ? QByteArrayLiteral("OK")
                                                       : QByteArrayLiteral("Error");
        const QByteArray framing = m_chunkedResponse
            ? QByteArrayLiteral("Transfer-Encoding: chunked\r\n")
            : QByteArrayLiteral("Content-Length: ")
                + QByteArray::number(m_responseBody.size() + (m_completeResponse ? 0 : 1)) + "\r\n";
        const QByteArray body = m_chunkedResponse
            ? QByteArray::number(m_responseBody.size(), 16) + "\r\n" + m_responseBody + "\r\n"
                + (m_completeResponse ? QByteArray("0\r\n\r\n") : QByteArray())
            : m_responseBody;
        const QByteArray response = QByteArrayLiteral("HTTP/1.1 ")
                                    + QByteArray::number(m_statusCode) + ' ' + reason
                                    + QByteArrayLiteral("\r\nContent-Type: application/json\r\n")
                                    + framing + QByteArrayLiteral("Connection: close\r\n\r\n")
                                    + body;
        m_socket->write(response);
        m_socket->flush();
    }

    QTcpServer m_server;
    QTcpSocket* m_socket = nullptr;
    QByteArray m_request;
    QByteArray m_responseBody;
    int m_statusCode = 200;
    bool m_holdResponse = false;
    bool m_requestCaptured = false;
    bool m_responseSent = false;
    bool m_chunkedResponse = false;
    bool m_completeResponse = true;
};

sceneforge::ai::AiServiceProfile profileFor(const MockHttpServer& server)
{
    sceneforge::ai::AiServiceProfile profile;
    profile.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    profile.name = QStringLiteral("本机模拟文本服务");
    profile.capability = QStringLiteral("text");
    profile.protocol = QStringLiteral("openai_compatible");
    profile.endpoint = server.endpoint().toString();
    profile.model = QStringLiteral("test-model");
    profile.dataHandlingNote = QStringLiteral("本机模拟服务，不发送至外部网络。");
    return profile;
}

void verifyStructuredResponseAndRequestScope()
{
    const QByteArray responseBody = R"({
        "id": "test-response",
        "choices": [{"message": {"role": "assistant", "content": "{\"synopsis\":\"收到一封迟到的信。\"}"}}],
        "usage": {"prompt_tokens": 12, "completion_tokens": 5}
    })";
    MockHttpServer server(200, responseBody);
    sceneforge::ai::AiTextServiceAdapter adapter;
    const QString secret = QStringLiteral("synthetic-test-token");
    const QString userContent = QStringLiteral("请根据一句创意整理故事梗概。");
    QString validationError;
    const QString taskId = adapter.submit(profileFor(server), secret,
                                          QStringLiteral("仅返回 JSON 对象。"),
                                          userContent, true, 1, &validationError);
    require(!taskId.isEmpty(), validationError);

    bool completed = false;
    QString generatedText;
    QVariantMap usage;
    QEventLoop wait;
    QObject::connect(&adapter, &sceneforge::ai::AiTextServiceAdapter::completionReady,
                     &wait, [&](const QString& resultTaskId,
                                const QString& text,
                                const QVariantMap& resultUsage) {
        if (resultTaskId != taskId) {
            return;
        }
        completed = true;
        generatedText = text;
        usage = resultUsage;
        wait.quit();
    });
    QObject::connect(&adapter, &sceneforge::ai::AiTextServiceAdapter::requestFailed,
                     &wait, [&](const QString& resultTaskId,
                                const QString& category,
                                const QString& message) {
        if (resultTaskId == taskId) {
            wait.exit(1);
            std::cerr << "Unexpected adapter failure (" << category.toStdString()
                      << "): " << message.toStdString() << '\n';
        }
    });
    QTimer::singleShot(5000, &wait, &QEventLoop::quit);
    wait.exec();

    require(completed, QStringLiteral("模拟服务没有返回结构化文本候选。"));
    require(generatedText.contains(QStringLiteral("迟到的信")),
            QStringLiteral("文本候选内容解析错误。"));
    require(usage.value(QStringLiteral("prompt_tokens")).toInt() == 12,
            QStringLiteral("服务用量信息没有随结果返回。"));
    require(server.request().startsWith("POST /v1/chat/completions "),
            QStringLiteral("请求路径没有追加 OpenAI 兼容文本接口。"));
    require(server.request().contains("Authorization: Bearer synthetic-test-token"),
            QStringLiteral("请求没有使用系统凭据接口提供的服务密钥。"));

    const qsizetype bodyStart = server.request().indexOf("\r\n\r\n") + 4;
    const QJsonDocument requestDocument = QJsonDocument::fromJson(
        server.request().mid(bodyStart));
    const QJsonObject requestObject = requestDocument.object();
    require(requestObject.value(QStringLiteral("model")).toString()
                == QStringLiteral("test-model"),
            QStringLiteral("请求中没有选择当前服务的模型。"));
    require(requestObject.value(QStringLiteral("response_format")).toObject()
                .value(QStringLiteral("type")).toString() == QStringLiteral("json_object"),
            QStringLiteral("结构化生成没有请求 JSON 对象响应。"));
    require(requestObject.value(QStringLiteral("messages")).toArray().size() == 2,
            QStringLiteral("系统指令和用户内容没有按消息范围组装。"));
    require(!requestObject.contains(QStringLiteral("n")),
            QStringLiteral("单候选请求不应发送多候选参数。"));
}

void verifyMultipleCandidateResponse()
{
    const QByteArray responseBody = R"({
        "choices": [
            {"message": {"role": "assistant", "content": "版本甲"}},
            {"message": {"role": "assistant", "content": "版本乙"}}
        ],
        "usage": {"completion_tokens": 30}
    })";
    MockHttpServer server(200, responseBody);
    sceneforge::ai::AiTextServiceAdapter adapter;
    QString validationError;
    const QString taskId = adapter.submit(profileFor(server), QStringLiteral("test-token"),
                                          QString(), QStringLiteral("生成三个版本"),
                                          false, 3, &validationError);
    require(!taskId.isEmpty(), validationError);

    QStringList receivedCandidates;
    QEventLoop wait;
    QObject::connect(&adapter, &sceneforge::ai::AiTextServiceAdapter::candidatesReady,
                     &wait, [&](const QString& resultTaskId,
                                const QStringList& candidates,
                                const QVariantMap&) {
        if (resultTaskId == taskId) {
            receivedCandidates = candidates;
            wait.quit();
        }
    });
    QTimer::singleShot(5000, &wait, &QEventLoop::quit);
    wait.exec();
    require(receivedCandidates == QStringList{QStringLiteral("版本甲"),
                                               QStringLiteral("版本乙")},
            QStringLiteral("服务少于请求数返回候选时，已返回内容没有完整保留。"));

    const qsizetype bodyStart = server.request().indexOf("\r\n\r\n") + 4;
    const QJsonObject request = QJsonDocument::fromJson(
        server.request().mid(bodyStart)).object();
    require(request.value(QStringLiteral("n")).toInt() == 3,
            QStringLiteral("请求没有向兼容服务声明需要三个候选。"));
}

void verifyAuthenticationFailure()
{
    MockHttpServer server(401, R"({"error":{"message":"invalid synthetic-token credential"}})");
    sceneforge::ai::AiTextServiceAdapter adapter;
    QString validationError;
    const QString taskId = adapter.submit(profileFor(server), QStringLiteral("synthetic-token"),
                                          QString(), QStringLiteral("测试认证失败"),
                                          false, 1, &validationError);
    require(!taskId.isEmpty(), validationError);

    QString errorCategory;
    QString errorMessage;
    QEventLoop wait;
    QObject::connect(&adapter, &sceneforge::ai::AiTextServiceAdapter::requestFailed,
                     &wait, [&](const QString& resultTaskId,
                                const QString& category,
                                const QString& message) {
        if (resultTaskId == taskId) {
            errorCategory = category;
            errorMessage = message;
            wait.quit();
        }
    });
    QTimer::singleShot(5000, &wait, &QEventLoop::quit);
    wait.exec();
    require(errorCategory == QStringLiteral("authentication_error"),
            QStringLiteral("HTTP 401 没有分类为认证失败。"));
    require(!errorMessage.contains(QStringLiteral("synthetic-token"))
                && errorMessage.contains(QStringLiteral("[已隐藏]")),
            QStringLiteral("适配器错误回调泄露了请求凭据。"));
}

void verifyResponseSizeLimit()
{
    constexpr qsizetype maximumBytes = 16 * 1024 * 1024;
    for (int scenario = 0; scenario < 3; ++scenario) {
        QByteArray body = R"({"choices":[{"message":{"content":"bounded candidate"}}]})";
        body.append(QByteArray(maximumBytes - body.size() + (scenario == 0 ? 0 : 1), ' '));
        // 超限响应保持连接且不发送结束标记，必须在 finished 之前中止接收。
        MockHttpServer server(200, body, false, scenario == 2, scenario == 0);
        sceneforge::ai::AiTextServiceAdapter adapter;
        QString category, candidate, error;
        int failures = 0;
        QObject::connect(&adapter, &sceneforge::ai::AiTextServiceAdapter::requestFailed,
                         &adapter, [&](const QString&, const QString& value, const QString&) {
            category = value;
            ++failures;
        });
        QObject::connect(&adapter, &sceneforge::ai::AiTextServiceAdapter::completionReady,
                         &adapter, [&](const QString&, const QString& value, const QVariantMap&) {
            candidate = value;
        });
        const auto task = adapter.submit(profileFor(server), QStringLiteral("size-test-secret"),
                                         {}, QStringLiteral("bounded request"), false, 1, &error);
        require(!task.isEmpty(), error);
        waitUntil([&] { return !candidate.isEmpty() || failures > 0; });
        require(scenario == 0
                    ? candidate == QStringLiteral("bounded candidate") && failures == 0
                    : candidate.isEmpty() && failures == 1 && category == QStringLiteral("response_too_large"),
                QStringLiteral("响应限额未覆盖边界或未结束的定长／分块响应。"));
        require(!adapter.cancel(task), QStringLiteral("终结后的请求仍残留在适配器中。"));
    }
}

void verifyGenerationResponseSafety()
{
    const QString secret = QStringLiteral("synthetic-response-safety-key");
    for (int scenario = 0; scenario < 4; ++scenario) {
        const QString candidate(scenario == 3 ? 32 : scenario == 1 ? 2000001 : 2000000, QChar(u'x'));
        const auto body = scenario == 0
            ? QJsonDocument(QJsonObject{{"error", QJsonObject{{"message", "Invalid key: " + secret}}}}).toJson()
            : QJsonDocument(QJsonObject{{"choices", QJsonArray{
                  QJsonObject{{"message", QJsonObject{{"content", candidate}}}}}}}).toJson(QJsonDocument::Compact);
        MockHttpServer server(scenario == 0 ? 401 : 200, body);
        QTemporaryDir library;
        MemoryCredentialStore credentials;
        sceneforge::ai::AiSettingsController settings(&credentials);
        const auto profileId = settings.upsertProfile(profileFor(server).toVariantMap(false));
        require(!profileId.isEmpty() && settings.saveCredential(profileId, secret), settings.errorMessage());
        sceneforge::project::ProjectController project;
        require(project.setLibraryRoot(library.path()) && project.createProject(QStringLiteral("响应保护"), {}), project.errorMessage());
        const auto block = project.scriptBlocks().first().toMap().value("id").toString();
        sceneforge::ai::AiGenerationController generation(&project, &settings, &credentials);
        const auto task = generation.prepareTask("script_generate", "script_block", block,
                                                 profileId, false, false, false, "Generate candidate.");
        require(!task.isEmpty(), generation.errorMessage());
        if (scenario == 3) {
            executeProjectSql(project.currentProjectPath(), QStringLiteral(
                "CREATE TRIGGER deny_ai_candidate BEFORE UPDATE ON ai_generation_tasks "
                "WHEN NEW.status='succeeded' BEGIN SELECT RAISE(ABORT, 'simulated write failure'); END"));
        }
        require(generation.submitPreparedTask(task), generation.errorMessage());
        waitUntil([&] { return !generation.busy(); });
        require(!project.aiGenerationBusy(), QStringLiteral("终结任务未解除作品切换保护。"));
        require(!generation.errorMessage().contains(secret), QStringLiteral("界面错误泄露密钥。"));
        const auto path = project.currentProjectPath();
        if (scenario == 3) {
            require(project.saveStatus() == "failed" && !project.closeProject()
                        && project.aiTask(task).value("status") == "succeeded"
                        && project.aiTask(task).value("candidateText") == candidate,
                    QStringLiteral("落盘失败时丢弃了可重试保存的候选。"));
            executeProjectSql(path, QStringLiteral("DROP TRIGGER deny_ai_candidate"));
            project.retrySave();
            waitUntil([&] { return project.saveStatus() == "saved"; });
        }
        require(project.closeProject() && project.openProject(path), project.errorMessage());
        const auto restored = project.aiTask(task);
        require(restored.value("status").toString() == (scenario >= 2 ? "succeeded" : "failed"),
                QStringLiteral("候选长度边界或失败状态未正确持久化。"));
        if (scenario == 0) {
            require(!restored.value("errorMessage").toString().contains(secret)
                        && restored.value("errorMessage").toString().contains(QStringLiteral("[已隐藏]")),
                    QStringLiteral("作品持久化了服务回显的凭据。"));
        } else if (scenario == 1) {
            require(restored.value("errorCategory") == "invalid_response"
                        && restored.value("candidateText").toString().isEmpty(),
                    QStringLiteral("过长候选未转为可重试的失败任务。"));
        } else {
            require(restored.value("candidateText").toString() == candidate,
                    QStringLiteral("合法长度上限的候选丢失。"));
        }
        if (scenario < 2) {
            const auto retry = generation.prepareRetry(task);
            require(!retry.isEmpty() && generation.cancelTask(retry), generation.errorMessage());
        }
        require(project.closeProject(), project.errorMessage());
    }
}

void verifyPendingRequestsProtectProject()
{
    const QByteArray response = R"({"choices":[{"message":{"content":"preserved candidate"}}]})";
    MockHttpServer first(200, response, true), second(200, response, true), abandoned(200, response, true);
    QTemporaryDir library;
    MemoryCredentialStore credentials;
    sceneforge::ai::AiSettingsController settings(&credentials);
    const auto addProfile = [&](const MockHttpServer& server) {
        const auto id = settings.upsertProfile(profileFor(server).toVariantMap(false));
        require(!id.isEmpty() && settings.saveCredential(id, "test-only-secret"), settings.errorMessage());
        return id;
    };
    const auto firstProfile = addProfile(first), secondProfile = addProfile(second), abandonedProfile = addProfile(abandoned);
    sceneforge::project::ProjectController project;
    require(project.setLibraryRoot(library.path()) && project.createProject("Other", {}), project.errorMessage());
    const auto otherPath = project.currentProjectPath();
    require(project.closeProject() && project.createProject("Active", {}), project.errorMessage());
    const auto path = project.currentProjectPath();
    const auto block = project.scriptBlocks().first().toMap().value("id").toString();
    QString abandonedTask;
    {
        sceneforge::ai::AiGenerationController generation(&project, &settings, &credentials);
        const auto prepare = [&](const QString& profile) {
            const auto id = generation.prepareTask("script_generate", "script_block", block,
                                                   profile, false, false, false, "Continue.");
            require(!id.isEmpty(), generation.errorMessage());
            return id;
        };
        const auto firstTask = prepare(firstProfile), secondTask = prepare(secondProfile);
        require(generation.submitPreparedTask(firstTask) && generation.submitPreparedTask(secondTask), generation.errorMessage());
        waitUntil([&] { return first.captured() && second.captured(); });
        require(project.aiGenerationBusy() && !project.closeProject() && !project.openProject(otherPath)
                    && !project.createProject("Blocked", {}) && !project.setLibraryRoot(library.filePath("other"))
                    && project.currentProjectPath() == path, QStringLiteral("运行中的 AI 请求未阻止作品切换。"));
        first.release();
        waitUntil([&] { return project.aiTask(firstTask).value("status") == "succeeded"; });
        require(project.aiGenerationBusy() && !project.closeProject(), QStringLiteral("一个请求完成后错误地解除其余请求的保护。"));
        require(generation.cancelTask(secondTask), generation.errorMessage());
        waitUntil([&] { return !generation.busy(); });
        require(!project.aiGenerationBusy() && project.closeProject() && project.openProject(path), project.errorMessage());
        require(project.aiTask(firstTask).value("candidateText") == "preserved candidate"
                    && project.aiTask(secondTask).value("status") == "cancelled", QStringLiteral("完成或取消结果未保留。"));
        abandonedTask = prepare(abandonedProfile);
        require(generation.submitPreparedTask(abandonedTask), generation.errorMessage());
        waitUntil([&] { return abandoned.captured(); });
    }
    require(!project.aiGenerationBusy() && project.closeProject() && project.openProject(path),
            QStringLiteral("生成控制器销毁后残留作品锁。"));
    require(project.aiTask(abandonedTask).value("status") == "interrupted", QStringLiteral("关闭后未恢复中断任务。"));
    require(project.closeProject(), project.errorMessage());
}

void verifyCancellation()
{
    MockHttpServer server(200, R"({})", true);
    sceneforge::ai::AiTextServiceAdapter adapter;
    QString validationError;
    const QString taskId = adapter.submit(profileFor(server), QStringLiteral("synthetic-token"),
                                          QString(), QStringLiteral("测试取消"),
                                          false, 1, &validationError);
    require(!taskId.isEmpty(), validationError);

    bool cancelAccepted = false;
    QString errorCategory;
    QEventLoop wait;
    QObject::connect(&server, &MockHttpServer::requestCaptured, &wait, [&] {
        cancelAccepted = adapter.cancel(taskId);
    });
    QObject::connect(&adapter, &sceneforge::ai::AiTextServiceAdapter::requestFailed,
                     &wait, [&](const QString& resultTaskId,
                                const QString& category,
                                const QString&) {
        if (resultTaskId == taskId) {
            errorCategory = category;
            wait.quit();
        }
    });
    QTimer::singleShot(5000, &wait, &QEventLoop::quit);
    wait.exec();
    require(cancelAccepted && errorCategory == QStringLiteral("cancelled"),
            QStringLiteral("执行中的请求不能取消或没有返回取消状态。"));
}

void verifyGenerationFailureAndRunningCancellation()
{
    MockHttpServer failureServer(
        401, QByteArrayLiteral(R"({"error":{"message":"invalid test credential"}})"));
    MockHttpServer cancellationServer(200, QByteArrayLiteral("{}"), true);
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建生成失败/取消测试目录。"));

    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settingsController(&credentialStore);
    const QString failureProfileId = settingsController.upsertProfile(
        profileFor(failureServer).toVariantMap(false));
    const QString cancellationProfileId = settingsController.upsertProfile(
        profileFor(cancellationServer).toVariantMap(false));
    require(!failureProfileId.isEmpty() && !cancellationProfileId.isEmpty(),
            QStringLiteral("无法配置失败/取消测试服务：") + settingsController.errorMessage());
    require(settingsController.saveCredential(failureProfileId, QStringLiteral("test-only-secret"))
                && settingsController.saveCredential(cancellationProfileId,
                                                      QStringLiteral("test-only-secret")),
            QStringLiteral("无法保存失败/取消测试凭据：") + settingsController.errorMessage());

    sceneforge::project::ProjectController projectController;
    require(projectController.setLibraryRoot(temporaryDirectory.path()),
            projectController.errorMessage());
    require(projectController.createProject(QStringLiteral("生成失败与取消保护"), {}),
            projectController.errorMessage());
    const QString blockId = projectController.scriptBlocks().first().toMap()
                                .value(QStringLiteral("id")).toString();
    const QString originalText = QStringLiteral("顾遥把信封锁进抽屉。\n");
    require(projectController.updateScriptBlock(blockId, QStringLiteral("action"), originalText),
            projectController.errorMessage());

    sceneforge::ai::AiGenerationController generationController(
        &projectController, &settingsController, &credentialStore);
    const auto prepareTask = [&generationController, &projectController](const QString& profileId,
                                                                         const QString& instruction) {
        const QString taskId = generationController.prepareTask(
            QStringLiteral("script_generate"), QStringLiteral("script_block"),
            projectController.scriptBlocks().first().toMap()
                .value(QStringLiteral("id")).toString(),
            profileId, false, false, true, instruction);
        require(!taskId.isEmpty(), generationController.errorMessage());
        return taskId;
    };

    const qsizetype initialVersionCount = projectController.scriptVersions().size();
    const QString failedTaskId = prepareTask(failureProfileId,
                                             QStringLiteral("生成后续剧情候选。"));
    QEventLoop failureWait;
    QObject::connect(&projectController,
                     &sceneforge::project::ProjectController::aiGenerationTasksChanged,
                     &failureWait, [&] {
        if (projectController.aiTask(failedTaskId).value(QStringLiteral("status")).toString()
            == QStringLiteral("failed")) {
            failureWait.quit();
        }
    });
    require(generationController.submitPreparedTask(failedTaskId),
            generationController.errorMessage());
    QTimer::singleShot(5000, &failureWait, &QEventLoop::quit);
    failureWait.exec();
    const QVariantMap failedTask = projectController.aiTask(failedTaskId);
    require(failedTask.value(QStringLiteral("status")).toString() == QStringLiteral("failed")
                && failedTask.value(QStringLiteral("errorCategory")).toString()
                       == QStringLiteral("authentication_error")
                && failedTask.value(QStringLiteral("candidateText")).toString().isEmpty()
                && projectController.scriptText() == originalText
                && projectController.scriptVersions().size() == initialVersionCount,
            QStringLiteral("服务失败没有保存失败状态，或失败候选影响了正式剧本/版本。"));

    const QString retryTaskId = generationController.prepareRetry(failedTaskId);
    require(!retryTaskId.isEmpty(), generationController.errorMessage());
    require(projectController.aiTask(retryTaskId).value(QStringLiteral("status")).toString()
                    == QStringLiteral("awaiting_confirmation")
                && failureServer.request().count("POST /v1/chat/completions") == 1,
            QStringLiteral("重试没有创建待确认的新任务，或在复核前再次发送请求。"));
    require(generationController.cancelTask(retryTaskId), generationController.errorMessage());

    const QString runningTaskId = prepareTask(cancellationProfileId,
                                              QStringLiteral("生成后取消的候选。"));
    bool cancelAccepted = false;
    QEventLoop requestWait;
    QObject::connect(&cancellationServer, &MockHttpServer::requestCaptured, &requestWait, [&] {
        cancelAccepted = generationController.cancelTask(runningTaskId);
        requestWait.quit();
    });
    require(generationController.submitPreparedTask(runningTaskId),
            generationController.errorMessage());
    QTimer::singleShot(5000, &requestWait, &QEventLoop::quit);
    requestWait.exec();
    QEventLoop settleWait;
    QTimer::singleShot(100, &settleWait, &QEventLoop::quit);
    settleWait.exec();
    const QVariantMap cancelledTask = projectController.aiTask(runningTaskId);
    require(cancelAccepted && cancellationServer.request().startsWith(
                "POST /v1/chat/completions ")
                && cancelledTask.value(QStringLiteral("status")).toString()
                       == QStringLiteral("cancelled")
                && cancelledTask.value(QStringLiteral("candidateText")).toString().isEmpty()
                && projectController.scriptText() == originalText
                && projectController.scriptVersions().size() == initialVersionCount,
            QStringLiteral("运行中取消没有持久化，或候选改变了正式剧本/版本。状态=%1，取消=%2，请求=%3，候选空=%4，剧本不变=%5，版本数=%6/%7")
                .arg(cancelledTask.value(QStringLiteral("status")).toString())
                .arg(cancelAccepted)
                .arg(cancellationServer.request().startsWith("POST /v1/chat/completions "))
                .arg(cancelledTask.value(QStringLiteral("candidateText")).toString().isEmpty())
                .arg(projectController.scriptText() == originalText)
                .arg(projectController.scriptVersions().size())
                .arg(initialVersionCount));
}

void verifyStructuredScriptAnalysisPreview()
{
    MockHttpServer server(200, QByteArrayLiteral("{}"));
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建结构化分析测试目录。"));

    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settingsController(&credentialStore);
    const sceneforge::ai::AiServiceProfile profile = profileFor(server);
    const QString profileId = settingsController.upsertProfile(profile.toVariantMap(false));
    require(!profileId.isEmpty(), QStringLiteral("分析服务配置失败：")
                                      + settingsController.errorMessage());
    require(settingsController.saveCredential(profileId, QStringLiteral("test-only-secret")),
            QStringLiteral("分析凭据保存失败：") + settingsController.errorMessage());

    sceneforge::project::ProjectController projectController;
    require(projectController.setLibraryRoot(
                QDir(temporaryDirectory.path()).filePath(QStringLiteral("作品库"))),
            QStringLiteral("设置分析测试作品库失败：") + projectController.errorMessage());
    require(projectController.createProject(QStringLiteral("结构化分析测试"), QString(),
                                            QStringLiteral("series")),
            QStringLiteral("创建分析测试作品失败：") + projectController.errorMessage());
    const QVariantList scriptBlocks = projectController.scriptBlocks();
    require(!scriptBlocks.isEmpty(), QStringLiteral("分析测试作品没有初始剧本段落。"));
    const QString blockId = scriptBlocks.first().toMap().value(QStringLiteral("id")).toString();
    const QString originalText = QStringLiteral("顾遥把旧钥匙放回抽屉。");
    require(projectController.updateScriptBlock(blockId, QStringLiteral("action"), originalText),
            QStringLiteral("写入分析测试剧本失败：") + projectController.errorMessage());
    require(projectController.createEpisode(QStringLiteral("第二集")),
            QStringLiteral("创建第二集分析样例失败：") + projectController.errorMessage());
    const QVariantList secondEpisodeBlocks = projectController.scriptBlocks();
    require(!secondEpisodeBlocks.isEmpty(), QStringLiteral("第二集没有初始剧本段落。"));
    const QString secondBlockId = secondEpisodeBlocks.first().toMap()
                                      .value(QStringLiteral("id")).toString();
    const QString secondEpisodeText = QStringLiteral("顾遥收到姐姐发来的语音。");
    require(projectController.updateScriptBlock(secondBlockId, QStringLiteral("dialogue"),
                                                secondEpisodeText),
            QStringLiteral("写入第二集分析剧本失败：") + projectController.errorMessage());

    sceneforge::ai::AiGenerationController generationController(
        &projectController, &settingsController, &credentialStore);
    const QString taskId = generationController.prepareTask(
        QStringLiteral("script_analysis"), QStringLiteral("script_block"), blockId,
        profileId, false, false, true, QStringLiteral("检查连续性。"));
    require(!taskId.isEmpty(), generationController.errorMessage());
    const QVariantMap task = projectController.aiTask(taskId);
    const QString requestText = task.value(QStringLiteral("requestText")).toString();
    const QString systemInstruction = task.value(QStringLiteral("systemInstruction")).toString();
    const QJsonObject analysisManifest = QJsonDocument::fromJson(
        task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    require(requestText.contains(QStringLiteral("可引用剧本段落清单"))
                && requestText.contains(QStringLiteral("ID: ") + blockId)
                && requestText.contains(originalText)
                && analysisManifest.value(QStringLiteral("analysisCategoryVersion")).toInt() == 1
                && systemInstruction.contains(QStringLiteral("sceneforge.script-analysis.v1"))
                && systemInstruction.contains(QStringLiteral("sourceId"))
                && systemInstruction.contains(QStringLiteral("theme"))
                && systemInstruction.contains(QStringLiteral("character_goal"))
                && systemInstruction.contains(QStringLiteral("conflict"))
                && systemInstruction.contains(QStringLiteral("pacing"))
                && systemInstruction.contains(QStringLiteral("target_duration"))
                && systemInstruction.contains(QStringLiteral("目标时长未提供时不得编造目标或精确估算"))
                && systemInstruction.contains(QStringLiteral("quote 必须是对应原文中的连续片段"))
                && server.request().isEmpty(),
            QStringLiteral("结构化分析预览未包含稳定段落引用和创作建议维度，或预览时提前发送了请求。"));

    const QString projectAnalysisTaskId = generationController.prepareTask(
        QStringLiteral("script_analysis"), QStringLiteral("project"),
        projectController.currentProjectId(), profileId, false, false, true,
        QStringLiteral("检查全剧连续性。"));
    require(!projectAnalysisTaskId.isEmpty(), generationController.errorMessage());
    const QVariantMap projectAnalysisTask = projectController.aiTask(projectAnalysisTaskId);
    const QString projectAnalysisRequest = projectAnalysisTask
                                               .value(QStringLiteral("requestText")).toString();
    require(projectAnalysisRequest.contains(QStringLiteral("ID: ") + blockId)
                && projectAnalysisRequest.contains(QStringLiteral("ID: ") + secondBlockId)
                && projectAnalysisRequest.contains(originalText)
                && projectAnalysisRequest.contains(secondEpisodeText)
                && projectAnalysisTask.value(QStringLiteral("targetType")).toString()
                       == QStringLiteral("project"),
            QStringLiteral("全剧分析预览未覆盖多集剧本及其稳定段落引用。"));
}

void verifyScriptOperationTargetMatrix()
{
    MockHttpServer server(200, QByteArrayLiteral("{}"));
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建剧本操作范围测试目录。"));

    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settingsController(&credentialStore);
    const sceneforge::ai::AiServiceProfile profile = profileFor(server);
    const QString profileId = settingsController.upsertProfile(profile.toVariantMap(false));
    require(!profileId.isEmpty(), settingsController.errorMessage());
    require(settingsController.saveCredential(profileId, QStringLiteral("test-only-secret")),
            settingsController.errorMessage());

    sceneforge::project::ProjectController projectController;
    require(projectController.setLibraryRoot(temporaryDirectory.path()),
            projectController.errorMessage());
    require(projectController.createProject(QStringLiteral("剧本操作范围矩阵"), {},
                                            QStringLiteral("series")),
            projectController.errorMessage());
    const QString episodeId = projectController.currentEpisodeId();
    require(projectController.createScene(), projectController.errorMessage());
    const QString sceneId = projectController.scenes().first().toMap()
                                .value(QStringLiteral("id")).toString();
    const QString blockId = projectController.scriptBlocks().first().toMap()
                                .value(QStringLiteral("id")).toString();
    const QString originalText = QStringLiteral("顾遥：先把这件事说清楚。\n");
    const QString actionText = QStringLiteral("顾遥推开门，停在走廊尽头。\n");
    require(projectController.setScriptBlockScene(blockId, sceneId),
            projectController.errorMessage());
    require(projectController.updateScriptBlock(blockId, QStringLiteral("dialogue"), originalText),
            projectController.errorMessage());
    require(projectController.createScriptBlock(QStringLiteral("action"), sceneId),
            projectController.errorMessage());
    const QString actionBlockId = projectController.scriptBlocks().last().toMap()
                                      .value(QStringLiteral("id")).toString();
    require(projectController.updateScriptBlock(actionBlockId, QStringLiteral("action"),
                                                actionText),
            projectController.errorMessage());

    sceneforge::ai::AiGenerationController generationController(
        &projectController, &settingsController, &credentialStore);
    struct Target final {
        QString type;
        QString id;
        QString expectedContext;
    };
    const QList<Target> targets{
        {QStringLiteral("project"), projectController.currentProjectId(), originalText.trimmed()},
        {QStringLiteral("episode"), episodeId, originalText.trimmed()},
        {QStringLiteral("scene"), sceneId, originalText.trimmed()},
        {QStringLiteral("script_block"), actionBlockId, actionText.trimmed()},
        {QStringLiteral("script_block"), blockId, originalText.trimmed()}
    };
    const QStringList operations{
        QStringLiteral("script_generate"), QStringLiteral("script_continue"),
        QStringLiteral("script_rewrite"), QStringLiteral("script_compress"),
        QStringLiteral("script_expand"), QStringLiteral("script_polish"),
        QStringLiteral("script_style_adjust"), QStringLiteral("script_analysis")
    };
    for (const QString& operation : operations) {
        for (const auto& target : targets) {
            const QString taskId = generationController.prepareTask(
                operation, target.type, target.id, profileId,
                false, false, true, QStringLiteral("保持已有剧情事实。"));
            require(!taskId.isEmpty(),
                    operation + QStringLiteral(" / ") + target.type + QStringLiteral("：")
                        + generationController.errorMessage());
            const QVariantMap task = projectController.aiTask(taskId);
            const QJsonObject manifest = QJsonDocument::fromJson(
                task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
            require(task.value(QStringLiteral("status")).toString()
                        == QStringLiteral("awaiting_confirmation")
                        && task.value(QStringLiteral("targetType")).toString() == target.type
                        && task.value(QStringLiteral("targetId")).toString() == target.id
                        && !task.value(QStringLiteral("targetTitle")).toString().isEmpty()
                        && task.value(QStringLiteral("requestText")).toString()
                               .contains(target.expectedContext)
                        && !task.value(QStringLiteral("systemInstruction")).toString().isEmpty()
                        && server.request().isEmpty(),
                    operation + QStringLiteral(" / ") + target.type
                        + QStringLiteral("没有形成含目标上下文的发送预览，或预览时误发请求。"));
            if (operation != QStringLiteral("script_analysis")
                && operation != QStringLiteral("script_generate")
                && target.type != QStringLiteral("script_block")) {
                require(!manifest.value(QStringLiteral("targetScriptBlocks")).toArray().isEmpty(),
                        operation + QStringLiteral(" / ") + target.type
                            + QStringLiteral("没有锁定批量改写目标段落。"));
            }
            require(generationController.cancelTask(taskId), generationController.errorMessage());
            require(projectController.aiTask(taskId).value(QStringLiteral("status")).toString()
                        == QStringLiteral("cancelled")
                        && server.request().isEmpty(),
                    operation + QStringLiteral(" / ") + target.type
                        + QStringLiteral("取消前后误发请求，或取消状态未保存。"));
        }
    }

    const QString analysisResult = QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("format"), QStringLiteral("sceneforge.script-analysis.v1")},
        {QStringLiteral("findings"), QJsonArray{}}
    }).toJson(QJsonDocument::Compact));
    for (const auto& target : targets) {
        const QString taskId = generationController.prepareTask(
            QStringLiteral("script_analysis"), target.type, target.id, profileId,
            false, false, true, QStringLiteral("分析目标范围并提出可定位的建议。"));
        require(!taskId.isEmpty(), generationController.errorMessage());
        const QString originalScript = projectController.scriptText();
        const qsizetype originalVersionCount = projectController.scriptVersions().size();
        require(projectController.setAiTaskRunning(taskId), projectController.errorMessage());
        require(projectController.completeAiTask(taskId, analysisResult, {}),
                projectController.errorMessage());
        require(!projectController.acceptAiTask(taskId),
                QStringLiteral("分析结果在目标范围 ") + target.type
                    + QStringLiteral(" 被当作正式剧本采纳。"));
        projectController.clearError();
        require(projectController.aiTask(taskId).value(QStringLiteral("status")).toString()
                        == QStringLiteral("succeeded")
                    && projectController.scriptText() == originalScript
                    && projectController.scriptVersions().size() == originalVersionCount,
                QStringLiteral("分析结果改变了目标范围 ") + target.type
                    + QStringLiteral(" 的正式剧本或版本。"));
    }
}

void verifyScriptServiceResponseTargetMatrix()
{
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建剧本服务响应矩阵测试目录。"));
    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settingsController(&credentialStore);
    sceneforge::project::ProjectController projectController;
    require(projectController.setLibraryRoot(temporaryDirectory.path()),
            projectController.errorMessage());
    require(projectController.createProject(QStringLiteral("剧本服务响应矩阵"), {},
                                            QStringLiteral("series")),
            projectController.errorMessage());
    const QString episodeId = projectController.currentEpisodeId();
    require(projectController.createScene(), projectController.errorMessage());
    const QString sceneId = projectController.scenes().first().toMap()
                                .value(QStringLiteral("id")).toString();
    const QString initialBlockId = projectController.scriptBlocks().first().toMap()
                                       .value(QStringLiteral("id")).toString();
    require(projectController.setScriptBlockScene(initialBlockId, sceneId)
                && projectController.updateScriptBlock(
                    initialBlockId, QStringLiteral("action"),
                    QStringLiteral("顾遥把钥匙放在桌面上。\n"))
                && projectController.createScriptBlock(QStringLiteral("dialogue"), sceneId),
            projectController.errorMessage());
    const QString dialogueBlockId = projectController.scriptBlocks().last().toMap()
                                        .value(QStringLiteral("id")).toString();
    require(projectController.updateScriptBlock(
                dialogueBlockId, QStringLiteral("dialogue"),
                QStringLiteral("顾遥：这次由我来解释。\n")), projectController.errorMessage());
    const QList<QPair<QString, QString>> targets{
        {QStringLiteral("project"), projectController.currentProjectId()},
        {QStringLiteral("episode"), episodeId},
        {QStringLiteral("scene"), sceneId},
        {QStringLiteral("script_block"), initialBlockId},
        {QStringLiteral("script_block"), dialogueBlockId}
    };
    const QStringList operations{
        QStringLiteral("script_generate"), QStringLiteral("script_continue"),
        QStringLiteral("script_rewrite"), QStringLiteral("script_compress"),
        QStringLiteral("script_expand"), QStringLiteral("script_polish"),
        QStringLiteral("script_style_adjust"), QStringLiteral("script_analysis")
    };

    for (const QString& operation : operations) {
        for (const auto& target : targets) {
            const QString originalScript = projectController.scriptText();
            const QVariantList originalBlocks = projectController.scriptBlocks();
            const qsizetype originalVersionCount = projectController.scriptVersions().size();
            const QString caseLabel = operation + QStringLiteral(" / ") + target.first
                + QStringLiteral(" / ") + target.second;
            const bool hasMultipleCandidates = operation == QStringLiteral("script_generate")
                || operation == QStringLiteral("script_rewrite")
                || operation == QStringLiteral("script_compress")
                || operation == QStringLiteral("script_expand")
                || operation == QStringLiteral("script_polish")
                || operation == QStringLiteral("script_style_adjust");
            const int candidateCount = hasMultipleCandidates ? 3 : 1;

            MockHttpServer server(200, QByteArrayLiteral("{}"));
            const auto profile = profileFor(server);
            const QString profileId = settingsController.upsertProfile(
                profile.toVariantMap(false));
            require(!profileId.isEmpty(), settingsController.errorMessage());
            require(settingsController.saveCredential(profileId,
                                                       QStringLiteral("test-only-secret")),
                    settingsController.errorMessage());
            sceneforge::ai::AiGenerationController generationController(
                &projectController, &settingsController, &credentialStore);
            const QString taskId = generationController.prepareTask(
                operation, target.first, target.second, profileId,
                false, false, true, QStringLiteral("仅返回满足格式的测试候选。"),
                candidateCount);
            require(!taskId.isEmpty(), operation + QStringLiteral(" / ") + target.first
                        + QStringLiteral(" 请求准备失败：") + generationController.errorMessage());
            const QVariantMap task = projectController.aiTask(taskId);
            const QJsonObject manifest = QJsonDocument::fromJson(
                task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();

            QStringList responseCandidates;
            if (operation == QStringLiteral("script_generate")
                && target.first == QStringLiteral("project")) {
                for (int candidateIndex = 0; candidateIndex < candidateCount; ++candidateIndex) {
                    QJsonArray episodes;
                    for (const QVariant& value : projectController.episodes()) {
                        const QVariantMap episode = value.toMap();
                        episodes.append(QJsonObject{
                            {QStringLiteral("episodeId"), episode.value(QStringLiteral("id")).toString()},
                            {QStringLiteral("title"), episode.value(QStringLiteral("title")).toString()},
                            {QStringLiteral("text"), QStringLiteral("全剧候选 %1。")
                                 .arg(candidateIndex + 1)}
                        });
                    }
                    responseCandidates.append(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("format"), QStringLiteral("sceneforge.project-script.v1")},
                        {QStringLiteral("episodes"), episodes}
                    }).toJson(QJsonDocument::Compact)));
                }
            } else if (operation == QStringLiteral("script_analysis")) {
                const bool dialogueTarget = target.first == QStringLiteral("script_block")
                    && target.second == dialogueBlockId;
                const QString sourceId = dialogueTarget ? dialogueBlockId : initialBlockId;
                QString sourceText;
                for (const QVariant& value : originalBlocks) {
                    const QVariantMap block = value.toMap();
                    if (block.value(QStringLiteral("id")).toString() == sourceId) {
                        sourceText = block.value(QStringLiteral("text")).toString().trimmed();
                    }
                }
                const QJsonObject finding{
                    {QStringLiteral("sourceId"), sourceId},
                    {QStringLiteral("quote"), sourceText},
                    {QStringLiteral("category"), QStringLiteral("continuity")},
                    {QStringLiteral("severity"), QStringLiteral("low")},
                    {QStringLiteral("observation"), QStringLiteral("测试发现。")},
                    {QStringLiteral("reason"), QStringLiteral("用于验证服务响应持久化。")},
                    {QStringLiteral("suggestion"), QStringLiteral("人工复核。")}
                };
                const QJsonObject analysis{
                    {QStringLiteral("format"),
                     QStringLiteral("sceneforge.script-analysis.v1")},
                    {QStringLiteral("findings"), QJsonArray{finding}}
                };
                responseCandidates.append(QString::fromUtf8(
                    QJsonDocument(analysis).toJson(QJsonDocument::Compact)));
            } else if (operation == QStringLiteral("script_rewrite")
                       || operation == QStringLiteral("script_compress")
                       || operation == QStringLiteral("script_expand")
                       || operation == QStringLiteral("script_polish")
                       || operation == QStringLiteral("script_style_adjust")) {
                for (int candidateIndex = 0; candidateIndex < candidateCount; ++candidateIndex) {
                    if (target.first == QStringLiteral("script_block")) {
                        responseCandidates.append(operation + QStringLiteral(" 候选 %1。\n")
                                                      .arg(candidateIndex + 1));
                        continue;
                    }
                    QJsonArray rewrittenBlocks;
                    const QJsonArray targetBlocks = manifest.value(
                        QStringLiteral("targetScriptBlocks")).toArray();
                    for (const QJsonValue& value : targetBlocks) {
                        const QJsonObject block = value.toObject();
                        rewrittenBlocks.append(QJsonObject{
                            {QStringLiteral("blockId"), block.value(
                                 QStringLiteral("blockId"))},
                            {QStringLiteral("text"), operation + QStringLiteral(" 候选 %1。")
                                 .arg(candidateIndex + 1)}
                        });
                    }
                    responseCandidates.append(QString::fromUtf8(QJsonDocument(QJsonObject{
                        {QStringLiteral("format"),
                         QStringLiteral("sceneforge.script-block-rewrites.v1")},
                        {QStringLiteral("blocks"), rewrittenBlocks}
                    }).toJson(QJsonDocument::Compact)));
                }
            } else {
                for (int candidateIndex = 0; candidateIndex < candidateCount; ++candidateIndex) {
                    responseCandidates.append(operation + QStringLiteral(" 候选 %1。\n")
                                                  .arg(candidateIndex + 1));
                }
            }

            QJsonArray choices;
            for (const QString& candidate : responseCandidates) {
                choices.append(QJsonObject{{QStringLiteral("message"), QJsonObject{
                    {QStringLiteral("role"), QStringLiteral("assistant")},
                    {QStringLiteral("content"), candidate}
                }}});
            }
            server.setResponseBody(QJsonDocument(QJsonObject{
                {QStringLiteral("choices"), choices}
            }).toJson(QJsonDocument::Compact));

            bool taskFinished = false;
            QEventLoop wait;
            QObject::connect(&projectController,
                             &sceneforge::project::ProjectController::aiGenerationTasksChanged,
                             &wait, [&] {
                const QString status = projectController.aiTask(taskId)
                                           .value(QStringLiteral("status")).toString();
                if (status == QStringLiteral("succeeded") || status == QStringLiteral("failed")) {
                    taskFinished = true;
                    wait.quit();
                }
            });
            require(generationController.submitPreparedTask(taskId),
                    operation + QStringLiteral(" / ") + target.first
                        + QStringLiteral(" 提交失败：") + generationController.errorMessage());
            QTimer::singleShot(5000, &wait, &QEventLoop::quit);
            if (!taskFinished) {
                wait.exec();
            }

            const QVariantMap completedTask = projectController.aiTask(taskId);
            bool candidateCountMatches = true;
            if (hasMultipleCandidates) {
                QStringList savedCandidates;
                int selectedIndex = -1;
                candidateCountMatches = sceneforge::project::decodeScriptCandidates(
                    completedTask.value(QStringLiteral("candidateText")).toString(),
                    &savedCandidates, &selectedIndex)
                    && savedCandidates.size() == candidateCount && selectedIndex == 0;
            }
            require(taskFinished && !server.request().isEmpty() && candidateCountMatches
                        && completedTask.value(QStringLiteral("status")).toString()
                               == QStringLiteral("succeeded")
                        && !completedTask.value(QStringLiteral("candidateText")).toString().isEmpty()
                        && completedTask.value(QStringLiteral("targetType")).toString()
                               == target.first
                        && completedTask.value(QStringLiteral("targetId")).toString()
                               == target.second
                        && projectController.scriptText() == originalScript
                        && projectController.scriptBlocks() == originalBlocks
                        && projectController.scriptVersions().size() == originalVersionCount,
                    operation + QStringLiteral(" / ") + target.first
                        + QStringLiteral(" 服务响应没有成功持久化为候选，或提前修改了剧本。状态：")
                        + completedTask.value(QStringLiteral("status")).toString()
                        + QStringLiteral("；错误：")
                        + completedTask.value(QStringLiteral("errorMessage")).toString());

            if (operation == QStringLiteral("script_analysis")) {
                require(!projectController.acceptAiTask(taskId)
                            && projectController.scriptBlocks() == originalBlocks
                            && projectController.scriptVersions().size() == originalVersionCount
                            && projectController.aiTask(taskId).value(QStringLiteral("status"))
                                   .toString() == QStringLiteral("succeeded"),
                        caseLabel + QStringLiteral("分析结果改变了正式剧本或历史版本。"));
                projectController.clearError();
                continue;
            }
            if (operation == QStringLiteral("script_generate")
                && target.first == QStringLiteral("scene")) {
                // 场景候选须经界面的四项设定核对，专项 QML 测试验证此确认流程。
                require(projectController.aiTask(taskId).value(QStringLiteral("status"))
                            .toString() == QStringLiteral("succeeded"),
                        caseLabel + QStringLiteral("场景候选未保持待人工核对状态。"));
                continue;
            }

            const QString selectedText = responseCandidates.last();
            if (hasMultipleCandidates) {
                QString selectedEnvelope;
                require(sceneforge::project::encodeScriptCandidates(
                            responseCandidates, candidateCount - 1, &selectedEnvelope)
                            && projectController.updateAiTaskCandidate(taskId, selectedEnvelope),
                        caseLabel + QStringLiteral("切换候选失败：")
                            + projectController.errorMessage());
            }
            require(projectController.acceptAiTask(taskId),
                    caseLabel + QStringLiteral("采纳失败：") + projectController.errorMessage());
            const QVariantList acceptedBlocks = projectController.scriptBlocks();
            const QVariantList acceptedVersions = projectController.scriptVersions();
            require(projectController.aiTask(taskId).value(QStringLiteral("status"))
                        .toString() == QStringLiteral("accepted")
                        && acceptedVersions.size() == originalVersionCount + 1,
                    caseLabel + QStringLiteral("采纳状态或原稿/候选版本数量错误。"));

            const bool projectGeneration = operation == QStringLiteral("script_generate")
                && target.first == QStringLiteral("project");
            const bool insertion = operation == QStringLiteral("script_continue")
                || (operation == QStringLiteral("script_generate")
                    && target.first == QStringLiteral("episode"));
            QHash<QString, QString> replacements;
            if (!projectGeneration && !insertion) {
                if (target.first == QStringLiteral("script_block")) {
                    replacements.insert(target.second, selectedText);
                } else {
                    const QJsonArray rewrittenBlocks = QJsonDocument::fromJson(
                        selectedText.toUtf8()).object().value(QStringLiteral("blocks")).toArray();
                    for (const QJsonValue& value : rewrittenBlocks) {
                        const QJsonObject block = value.toObject();
                        replacements.insert(block.value(QStringLiteral("blockId")).toString(),
                                            block.value(QStringLiteral("text")).toString());
                    }
                }
            }
            qsizetype insertionIndex = originalBlocks.size();
            if (operation == QStringLiteral("script_continue")
                && (target.first == QStringLiteral("scene")
                    || target.first == QStringLiteral("script_block"))) {
                for (qsizetype index = 0; index < originalBlocks.size(); ++index) {
                    const QVariantMap block = originalBlocks.at(index).toMap();
                    const QString field = target.first == QStringLiteral("scene")
                        ? QStringLiteral("sceneId") : QStringLiteral("id");
                    if (block.value(field).toString() == target.second) {
                        insertionIndex = index + 1;
                    }
                }
            }
            require(acceptedBlocks.size() == originalBlocks.size() + (insertion ? 1 : 0),
                    caseLabel + QStringLiteral("采纳时错误地增删了段落。"));
            for (qsizetype index = 0; index < originalBlocks.size(); ++index) {
                const QVariantMap before = originalBlocks.at(index).toMap();
                const QVariantMap after = acceptedBlocks.at(
                    index + (insertion && index >= insertionIndex ? 1 : 0)).toMap();
                const QString id = before.value(QStringLiteral("id")).toString();
                require(after.value(QStringLiteral("id")) == before.value(QStringLiteral("id"))
                            && after.value(QStringLiteral("blockType"))
                                   == before.value(QStringLiteral("blockType"))
                            && after.value(QStringLiteral("sceneId"))
                                   == before.value(QStringLiteral("sceneId"))
                            && after.value(QStringLiteral("text")).toString()
                                   == replacements.value(id, before.value(
                                          QStringLiteral("text")).toString()),
                        caseLabel + QStringLiteral("改变了非目标正文、段落身份、类型或场次关联。"));
            }
            if (insertion) {
                const QVariantMap inserted = acceptedBlocks.at(insertionIndex).toMap();
                const QString expectedSceneId = target.first == QStringLiteral("scene")
                        || target.first == QStringLiteral("script_block")
                    ? sceneId : QString();
                require(inserted.value(QStringLiteral("text")).toString() == selectedText
                            && inserted.value(QStringLiteral("sceneId")).toString()
                                   == expectedSceneId,
                        caseLabel + QStringLiteral("续写/生成没有在目标位置插入选定正文。"));
            }
            const QVariantMap savedVersion = acceptedVersions.last().toMap();
            const QString expectedVersionText = projectGeneration
                ? QJsonDocument::fromJson(selectedText.toUtf8()).object()
                      .value(QStringLiteral("episodes")).toArray().first().toObject()
                      .value(QStringLiteral("text")).toString()
                : originalScript;
            require(savedVersion.value(QStringLiteral("text")).toString() == expectedVersionText
                        && savedVersion.value(QStringLiteral("versionType")).toString()
                               == (projectGeneration ? QStringLiteral("generated_candidate")
                                                     : QStringLiteral("user_edit")),
                    caseLabel + QStringLiteral("没有保留原稿或选定的全剧候选版本。"));
            require(!projectController.acceptAiTask(taskId)
                        && projectController.scriptBlocks() == acceptedBlocks
                        && projectController.scriptVersions() == acceptedVersions,
                    caseLabel + QStringLiteral("重复采纳产生了重复写入。"));
            projectController.clearError();

            const QString projectPath = projectController.currentProjectPath();
            require(projectController.closeProject() && projectController.openProject(projectPath),
                    caseLabel + QStringLiteral("重开失败：") + projectController.errorMessage());
            require(projectController.scriptBlocks() == acceptedBlocks
                        && projectController.scriptVersions() == acceptedVersions
                        && projectController.aiTask(taskId).value(QStringLiteral("status"))
                               .toString() == QStringLiteral("accepted"),
                    caseLabel + QStringLiteral("重开后没有恢复确认结果及版本。"));
        }
    }
}

void verifyProjectScriptGenerationFlow()
{
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建全剧生成测试目录。"));
    sceneforge::project::ProjectController controller;
    require(controller.setLibraryRoot(temporaryDirectory.path()), controller.errorMessage());
    require(controller.createProject(QStringLiteral("全剧生成"), {}, QStringLiteral("series")),
            controller.errorMessage());
    const QString firstEpisodeId = controller.currentEpisodeId();
    const QString firstOriginal = QStringLiteral("第一集正式剧本。 ");
    require(controller.updateScriptBlock(
                controller.scriptBlocks().first().toMap().value(QStringLiteral("id")).toString(),
                QStringLiteral("action"), firstOriginal), controller.errorMessage());
    require(controller.createEpisode(QStringLiteral("第二集")), controller.errorMessage());
    const QString secondEpisodeId = controller.currentEpisodeId();
    const QString secondOriginal = QStringLiteral("第二集正式剧本。");
    require(controller.updateScriptBlock(
                controller.scriptBlocks().first().toMap().value(QStringLiteral("id")).toString(),
                QStringLiteral("action"), secondOriginal), controller.errorMessage());

    const auto candidateFor = [&controller](const QString& suffix) {
        QJsonArray episodes;
        for (const QVariant& value : controller.episodes()) {
            const QVariantMap episode = value.toMap();
            episodes.append(QJsonObject{
                {QStringLiteral("episodeId"), episode.value(QStringLiteral("id")).toString()},
                {QStringLiteral("title"), episode.value(QStringLiteral("title")).toString()},
                {QStringLiteral("text"), episode.value(QStringLiteral("title")).toString() + suffix}
            });
        }
        return QString::fromUtf8(QJsonDocument(QJsonObject{
            {QStringLiteral("format"), QStringLiteral("sceneforge.project-script.v1")},
            {QStringLiteral("episodes"), episodes}
        }).toJson(QJsonDocument::Compact));
    };
    const QStringList candidates{candidateFor(QStringLiteral("方案一")),
                                 candidateFor(QStringLiteral("方案二")),
                                 candidateFor(QStringLiteral("方案三"))};
    QJsonArray choices;
    for (const QString& candidate : candidates) {
        choices.append(QJsonObject{{QStringLiteral("message"), QJsonObject{
            {QStringLiteral("content"), candidate}}}});
    }
    MockHttpServer server(200, QJsonDocument(QJsonObject{
        {QStringLiteral("choices"), choices}}).toJson(QJsonDocument::Compact));
    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settings(&credentialStore);
    const QString profileId = settings.upsertProfile(profileFor(server).toVariantMap(false));
    require(!profileId.isEmpty(), settings.errorMessage());
    require(settings.saveCredential(profileId, QStringLiteral("test-only-secret")),
            settings.errorMessage());
    sceneforge::ai::AiGenerationController generation(&controller, &settings, &credentialStore);
    const auto prepare = [&] (int count) {
        const QString id = generation.prepareTask(
            QStringLiteral("script_generate"), QStringLiteral("project"),
            controller.currentProjectId(), profileId, false, false, false,
            QStringLiteral("为各集生成连贯的候选剧本。"), count);
        require(!id.isEmpty(), generation.errorMessage());
        return id;
    };
    const QString taskId = prepare(3);
    const QVariantMap prepared = controller.aiTask(taskId);
    require(server.request().isEmpty()
                && prepared.value(QStringLiteral("requestText")).toString().contains(firstEpisodeId)
                && prepared.value(QStringLiteral("requestText")).toString().contains(secondEpisodeId)
                && !prepared.value(QStringLiteral("requestText")).toString().contains(firstOriginal)
                && prepared.value(QStringLiteral("systemInstruction")).toString()
                       .contains(QStringLiteral("sceneforge.project-script.v1")),
            QStringLiteral("全剧请求未显示固定身份清单，泄漏未选择正文，或预览时提前发送。"));
    QEventLoop wait;
    QObject::connect(&controller, &sceneforge::project::ProjectController::aiGenerationTasksChanged,
                     &wait, [&] {
        if (controller.aiTask(taskId).value(QStringLiteral("status")).toString()
            == QStringLiteral("succeeded")) {
            wait.quit();
        }
    });
    require(generation.submitPreparedTask(taskId), generation.errorMessage());
    QTimer::singleShot(5000, &wait, &QEventLoop::quit);
    wait.exec();
    require(controller.aiTask(taskId).value(QStringLiteral("status")).toString()
                == QStringLiteral("succeeded"), QStringLiteral("全剧模拟生成未成功返回。"));
    const QJsonObject request = QJsonDocument::fromJson(
        server.request().mid(server.request().indexOf("\r\n\r\n") + 4)).object();
    require(request.value(QStringLiteral("n")).toInt() == 3
                && request.value(QStringLiteral("response_format")).toObject()
                       .value(QStringLiteral("type")).toString() == QStringLiteral("json_object"),
            QStringLiteral("全剧请求未发送候选数或结构化响应要求。"));
    QStringList returned;
    int selected = -1;
    require(sceneforge::project::decodeScriptCandidates(
                controller.aiTask(taskId).value(QStringLiteral("candidateText")).toString(),
                &returned, &selected) && returned == candidates,
            QStringLiteral("全剧多个方案没有被完整保存。"));
    require(controller.scriptVersions().isEmpty() && controller.scriptText() == secondOriginal,
            QStringLiteral("全剧生成返回时提前写入版本或正式剧本。"));
    QString encoded;
    require(sceneforge::project::encodeScriptCandidates(returned, 1, &encoded),
            QStringLiteral("无法选择全剧第二方案。"));
    require(controller.updateAiTaskCandidate(taskId, encoded), controller.errorMessage());
    const QString path = controller.currentProjectPath();
    require(controller.closeProject(), controller.errorMessage());
    require(controller.openProject(path), controller.errorMessage());
    const bool accepted = controller.acceptAiTask(taskId);
    require(accepted, QStringLiteral("采纳全剧候选失败：") + controller.errorMessage());
    require(!controller.acceptAiTask(taskId), QStringLiteral("重复采纳全剧结果创建了重复版本。"));
    controller.clearError();
    for (const QString& id : {firstEpisodeId, secondEpisodeId}) {
        require(controller.selectEpisode(id), controller.errorMessage());
        require(controller.scriptVersions().size() == 1
                    && controller.scriptVersions().first().toMap()
                           .value(QStringLiteral("versionType")).toString()
                           == QStringLiteral("generated_candidate")
                    && controller.scriptVersions().first().toMap()
                           .value(QStringLiteral("contentStatus")).toString()
                           == QStringLiteral("candidate")
                    && controller.scriptVersions().first().toMap()
                           .value(QStringLiteral("text")).toString().endsWith(QStringLiteral("方案二"))
                    && controller.scriptText() == (id == firstEpisodeId ? firstOriginal : secondOriginal),
                QStringLiteral("全剧采纳没有逐集新增选中候选版本，或改写了正式稿。"));
    }

    // 第二集候选失效时，第一集也不能留下半成品版本。
    const QString invalidTask = prepare(1);
    QJsonObject invalidRoot = QJsonDocument::fromJson(candidates.first().toUtf8()).object();
    QJsonArray invalidEpisodes = invalidRoot.value(QStringLiteral("episodes")).toArray();
    QJsonObject invalidSecond = invalidEpisodes.at(1).toObject();
    invalidSecond.insert(QStringLiteral("episodeId"), QStringLiteral("unknown-episode"));
    invalidEpisodes[1] = invalidSecond;
    invalidRoot.insert(QStringLiteral("episodes"), invalidEpisodes);
    require(controller.setAiTaskRunning(invalidTask), controller.errorMessage());
    require(controller.completeAiTask(invalidTask,
                QString::fromUtf8(QJsonDocument(invalidRoot).toJson(QJsonDocument::Compact)), {}),
            controller.errorMessage());
    require(!controller.acceptAiTask(invalidTask), QStringLiteral("全剧采纳接受了未知剧集身份。"));
    controller.clearError();
    require(controller.updateAiTaskCandidate(invalidTask, candidates.first()), controller.errorMessage());
    require(controller.renameEpisode(secondEpisodeId, QStringLiteral("改名后")), controller.errorMessage());
    require(!controller.acceptAiTask(invalidTask), QStringLiteral("剧集改名后仍采纳了过期全剧候选。"));
    controller.clearError();
    require(controller.renameEpisode(secondEpisodeId, QStringLiteral("第二集")), controller.errorMessage());
    require(controller.moveEpisode(secondEpisodeId, -1), controller.errorMessage());
    require(!controller.acceptAiTask(invalidTask), QStringLiteral("剧集重排后仍采纳了过期全剧候选。"));
    controller.clearError();
    require(controller.moveEpisode(secondEpisodeId, 1), controller.errorMessage());
    for (const QString& id : {firstEpisodeId, secondEpisodeId}) {
        require(controller.selectEpisode(id), controller.errorMessage());
        require(controller.scriptVersions().size() == 1,
                QStringLiteral("拒绝失效全剧候选后仍追加了部分版本。"));
    }
    require(controller.acceptAiTask(invalidTask), controller.errorMessage());
    require(controller.closeProject(), controller.errorMessage());
    require(controller.openProject(path), controller.errorMessage());
    require(controller.aiTask(taskId).value(QStringLiteral("candidateText")).toString() == encoded,
            QStringLiteral("全剧采纳丢失了未选中的候选及选择状态。"));
    for (const QString& id : {firstEpisodeId, secondEpisodeId}) {
        require(controller.selectEpisode(id), controller.errorMessage());
        require(controller.scriptVersions().size() == 2
                    && controller.scriptText() == (id == firstEpisodeId ? firstOriginal : secondOriginal),
                QStringLiteral("全剧单/多方案版本未持久化，或重开后正式稿改变。"));
    }

    require(controller.selectEpisode(secondEpisodeId), controller.errorMessage());
    const qsizetype previousVersionCount = controller.scriptVersions().size();
    const QByteArray previousHttpRequest = server.request();
    const QString continuationTaskId = generation.prepareTask(
        QStringLiteral("script_continue"), QStringLiteral("project"),
        controller.currentProjectId(), profileId, false, false, true,
        QStringLiteral("从全剧结尾继续剧情。"));
    require(!continuationTaskId.isEmpty(), generation.errorMessage());
    const QVariantMap continuationTask = controller.aiTask(continuationTaskId);
    const QString continuationRequest = continuationTask
        .value(QStringLiteral("requestText")).toString();
    require(continuationTask.value(QStringLiteral("targetTitle")).toString()
                    .contains(QStringLiteral("全剧末尾续写"))
                && continuationTask.value(QStringLiteral("systemInstruction")).toString()
                       .contains(QStringLiteral("最后一集现有剧本结尾之后"))
                && continuationRequest.contains(firstOriginal.trimmed())
                && continuationRequest.contains(secondOriginal)
                && continuationRequest.contains(QStringLiteral("从全剧结尾继续剧情"))
                && server.request() == previousHttpRequest,
            QStringLiteral("全剧续写预览未包含所有剧集上下文或误发请求。"));
    require(controller.setAiTaskRunning(continuationTaskId), controller.errorMessage());
    const QString continuationText = QStringLiteral("新一集：失踪的剧本终于有了下落。\n");
    require(controller.completeAiTask(continuationTaskId, continuationText, {}),
            controller.errorMessage());
    require(controller.scriptText() == secondOriginal,
            QStringLiteral("全剧续写候选返回时提前更改了正式剧本。"));
    require(controller.acceptAiTask(continuationTaskId), controller.errorMessage());
    require(controller.selectEpisode(firstEpisodeId), controller.errorMessage());
    require(controller.scriptText() == firstOriginal,
            QStringLiteral("全剧末尾续写修改了最后一集之前的内容。"));
    require(controller.selectEpisode(secondEpisodeId), controller.errorMessage());
    const QVariantList continuedVersions = controller.scriptVersions();
    require(controller.scriptText().contains(secondOriginal)
                && controller.scriptText().contains(continuationText.trimmed())
                && continuedVersions.size() == previousVersionCount + 1
                && continuedVersions.last().toMap().value(QStringLiteral("text")).toString()
                       == secondOriginal,
            QStringLiteral("确认全剧续写后没有只追加到最后一集，或未保存其原稿版本。"));

    const QString movedTargetTaskId = generation.prepareTask(
        QStringLiteral("script_continue"), QStringLiteral("project"),
        controller.currentProjectId(), profileId, false, false, true,
        QStringLiteral("继续写下一集。"));
    require(!movedTargetTaskId.isEmpty(), generation.errorMessage());
    require(controller.setAiTaskRunning(movedTargetTaskId), controller.errorMessage());
    require(controller.completeAiTask(movedTargetTaskId,
                                      QStringLiteral("过期的全剧续写候选。"), {}),
            controller.errorMessage());
    require(controller.createEpisode(QStringLiteral("第三集")), controller.errorMessage());
    const QString thirdEpisodeId = controller.currentEpisodeId();
    require(controller.selectEpisode(secondEpisodeId), controller.errorMessage());
    const qsizetype secondEpisodeVersionCount = controller.scriptVersions().size();
    require(!controller.acceptAiTask(movedTargetTaskId),
            QStringLiteral("末尾剧集身份变化后仍接受过期的全剧续写候选。"));
    controller.clearError();
    require(controller.selectEpisode(thirdEpisodeId)
                && controller.scriptText().trimmed().isEmpty(),
            QStringLiteral("拒绝过期全剧续写时仍写入了新末尾剧集。"));
    require(controller.selectEpisode(secondEpisodeId)
                && controller.scriptVersions().size() == secondEpisodeVersionCount
                && controller.scriptText().contains(continuationText.trimmed()),
            QStringLiteral("拒绝过期全剧续写时修改了原目标剧集。"));

    const QString changedScriptTaskId = generation.prepareTask(
        QStringLiteral("script_continue"), QStringLiteral("project"),
        controller.currentProjectId(), profileId, false, false, true,
        QStringLiteral("从第三集现有剧本继续。"));
    require(!changedScriptTaskId.isEmpty(), generation.errorMessage());
    require(controller.setAiTaskRunning(changedScriptTaskId), controller.errorMessage());
    require(controller.completeAiTask(changedScriptTaskId,
                                      QStringLiteral("过期的第三集续写候选。"), {}),
            controller.errorMessage());
    require(controller.selectEpisode(thirdEpisodeId), controller.errorMessage());
    const QString thirdBlockId = controller.scriptBlocks().first().toMap()
                                     .value(QStringLiteral("id")).toString();
    const QString userUpdatedText = QStringLiteral("第三集用户后续补充的开场。\n");
    require(controller.updateScriptBlock(thirdBlockId, QStringLiteral("action"), userUpdatedText),
            controller.errorMessage());
    require(!controller.acceptAiTask(changedScriptTaskId),
            QStringLiteral("全剧剧本变化后仍接受基于旧上下文的续写候选。"));
    controller.clearError();
    require(controller.scriptText().contains(userUpdatedText.trimmed()),
            QStringLiteral("拒绝过期续写候选时覆盖了用户的新剧本内容。"));

    const QString renamedTargetTaskId = generation.prepareTask(
        QStringLiteral("script_continue"), QStringLiteral("project"),
        controller.currentProjectId(), profileId, false, false, true,
        QStringLiteral("检查末集标题快照。"));
    require(!renamedTargetTaskId.isEmpty(), generation.errorMessage());
    require(controller.setAiTaskRunning(renamedTargetTaskId), controller.errorMessage());
    require(controller.completeAiTask(renamedTargetTaskId,
                                      QStringLiteral("基于旧标题的续写。"), {}),
            controller.errorMessage());
    const qsizetype thirdVersionCountBeforeRename = controller.scriptVersions().size();
    require(controller.renameEpisode(thirdEpisodeId, QStringLiteral("第三集标题已修改")),
            controller.errorMessage());
    require(!controller.acceptAiTask(renamedTargetTaskId),
            QStringLiteral("末集标题变化后仍接受了过期的全剧续写候选。"));
    controller.clearError();
    require(controller.scriptVersions().size() == thirdVersionCountBeforeRename
                && controller.scriptText().contains(userUpdatedText.trimmed()),
            QStringLiteral("拒绝末集标题过期候选时创建了版本或修改了剧本。"));
    require(controller.renameEpisode(thirdEpisodeId, QStringLiteral("第三集")),
            controller.errorMessage());

    const QString reorderedTaskId = generation.prepareTask(
        QStringLiteral("script_continue"), QStringLiteral("project"),
        controller.currentProjectId(), profileId, false, false, true,
        QStringLiteral("检查剧集顺序快照。"));
    require(!reorderedTaskId.isEmpty(), generation.errorMessage());
    require(controller.setAiTaskRunning(reorderedTaskId), controller.errorMessage());
    require(controller.completeAiTask(reorderedTaskId,
                                      QStringLiteral("基于旧顺序的续写。"), {}),
            controller.errorMessage());
    require(controller.moveEpisode(firstEpisodeId, 1), controller.errorMessage());
    require(!controller.acceptAiTask(reorderedTaskId),
            QStringLiteral("全剧剧集顺序变化后仍接受了过期续写候选。"));
    controller.clearError();
    require(controller.selectEpisode(thirdEpisodeId), controller.errorMessage());
    require(controller.scriptText().contains(userUpdatedText.trimmed()),
            QStringLiteral("拒绝剧集顺序过期候选时修改了末集剧本。"));
    require(controller.moveEpisode(firstEpisodeId, -1), controller.errorMessage());

    require(controller.createBibleItem(QStringLiteral("character"), QStringLiteral("顾遥"),
                                      QStringLiteral("坚持查明真相。")),
            controller.errorMessage());
    const QString bibleItemId = controller.bibleItems().first().toMap()
                                    .value(QStringLiteral("id")).toString();
    const QString beforeContextExpiry = controller.scriptText();
    const QString changedBriefTaskId = generation.prepareTask(
        QStringLiteral("script_continue"), QStringLiteral("project"),
        controller.currentProjectId(), profileId, true, true, true,
        QStringLiteral("基于当前简报与设定继续。"));
    require(!changedBriefTaskId.isEmpty(), generation.errorMessage());
    require(controller.setAiTaskRunning(changedBriefTaskId), controller.errorMessage());
    require(controller.completeAiTask(changedBriefTaskId,
                                      QStringLiteral("基于旧简报的过期续写。"), {}),
            controller.errorMessage());
    require(controller.updateDraftField(QStringLiteral("theme"), QStringLiteral("新主题方向")),
            controller.errorMessage());
    require(!controller.acceptAiTask(changedBriefTaskId),
            QStringLiteral("简报在生成后变化时仍接受了全剧续写候选。"));
    controller.clearError();
    require(controller.scriptText() == beforeContextExpiry,
            QStringLiteral("拒绝简报过期续写时修改了正式剧本。"));

    const QString changedBibleTaskId = generation.prepareTask(
        QStringLiteral("script_continue"), QStringLiteral("project"),
        controller.currentProjectId(), profileId, true, true, true,
        QStringLiteral("基于当前设定继续。"));
    require(!changedBibleTaskId.isEmpty(), generation.errorMessage());
    require(controller.setAiTaskRunning(changedBibleTaskId), controller.errorMessage());
    require(controller.completeAiTask(changedBibleTaskId,
                                      QStringLiteral("基于旧设定的过期续写。"), {}),
            controller.errorMessage());
    require(controller.updateBibleItem(bibleItemId, QStringLiteral("顾遥"),
                                       QStringLiteral("决定先保护同伴。")),
            controller.errorMessage());
    require(!controller.acceptAiTask(changedBibleTaskId),
            QStringLiteral("创作圣经在生成后变化时仍接受了全剧续写候选。"));
    controller.clearError();
    require(controller.scriptText() == beforeContextExpiry,
            QStringLiteral("拒绝创作圣经过期续写时修改了正式剧本。"));
}

void verifyBatchScriptRewriteGenerationFlow()
{
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建批量改写测试目录。"));
    sceneforge::project::ProjectController controller;
    require(controller.setLibraryRoot(temporaryDirectory.path()), controller.errorMessage());
    require(controller.createProject(QStringLiteral("批量剧本改写"), {},
                                     QStringLiteral("series")), controller.errorMessage());
    const QString firstEpisodeId = controller.currentEpisodeId();
    require(controller.createScene(), controller.errorMessage());
    const QString firstSceneId = controller.scenes().first().toMap()
                                     .value(QStringLiteral("id")).toString();
    const QString firstBlockId = controller.scriptBlocks().first().toMap()
                                     .value(QStringLiteral("id")).toString();
    require(controller.setScriptBlockScene(firstBlockId, firstSceneId), controller.errorMessage());
    const QString firstOriginal = QStringLiteral("第一集第一场动作原稿。");
    require(controller.updateScriptBlock(firstBlockId, QStringLiteral("action"), firstOriginal),
            controller.errorMessage());
    require(controller.createScriptBlock(QStringLiteral("dialogue"), firstSceneId),
            controller.errorMessage());
    const QString secondBlockId = controller.scriptBlocks().last().toMap()
                                      .value(QStringLiteral("id")).toString();
    const QString secondOriginal = QStringLiteral("第一集第一场对白原稿。");
    require(controller.updateScriptBlock(secondBlockId, QStringLiteral("dialogue"), secondOriginal),
            controller.errorMessage());

    require(controller.createEpisode(QStringLiteral("第二集")), controller.errorMessage());
    const QString secondEpisodeId = controller.currentEpisodeId();
    require(controller.createScene(), controller.errorMessage());
    const QString secondSceneId = controller.scenes().first().toMap()
                                      .value(QStringLiteral("id")).toString();
    const QString thirdBlockId = controller.scriptBlocks().first().toMap()
                                     .value(QStringLiteral("id")).toString();
    require(controller.setScriptBlockScene(thirdBlockId, secondSceneId), controller.errorMessage());
    const QString thirdOriginal = QStringLiteral("第二集第一场动作原稿。");
    require(controller.updateScriptBlock(thirdBlockId, QStringLiteral("action"), thirdOriginal),
            controller.errorMessage());

    const QVariantMap context = controller.aiContextSnapshot(
        QStringLiteral("project"), controller.currentProjectId(), false, false, true);
    require(context.value(QStringLiteral("valid")).toBool(),
            context.value(QStringLiteral("error")).toString());
    const QJsonObject manifest = QJsonDocument::fromJson(
        context.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    const QJsonArray targets = manifest.value(QStringLiteral("targetScriptBlocks")).toArray();
    require(targets.size() == 3,
            QStringLiteral("全剧批量改写上下文没有列出每集的目标段落。"));

    QJsonArray choices;
    QStringList expectedCandidates;
    for (int candidateIndex = 0; candidateIndex < 3; ++candidateIndex) {
        QJsonArray blocks;
        for (const QJsonValue& value : targets) {
            const QString blockId = value.toObject().value(
                QStringLiteral("blockId")).toString();
            blocks.append(QJsonObject{
                {QStringLiteral("blockId"), blockId},
                {QStringLiteral("text"), QStringLiteral("方案%1：%2")
                     .arg(candidateIndex + 1).arg(blockId)}
            });
        }
        const QString candidate = QString::fromUtf8(QJsonDocument(QJsonObject{
            {QStringLiteral("format"), QStringLiteral("sceneforge.script-block-rewrites.v1")},
            {QStringLiteral("blocks"), blocks}
        }).toJson(QJsonDocument::Compact));
        expectedCandidates.append(candidate);
        choices.append(QJsonObject{{QStringLiteral("message"), QJsonObject{
            {QStringLiteral("content"), candidate}}}});
    }
    MockHttpServer server(200, QJsonDocument(QJsonObject{
        {QStringLiteral("choices"), choices},
        {QStringLiteral("usage"), QJsonObject{
            {QStringLiteral("prompt_tokens"), 80},
            {QStringLiteral("completion_tokens"), 45}
        }}
    }).toJson(QJsonDocument::Compact));

    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settings(&credentialStore);
    const QString profileId = settings.upsertProfile(profileFor(server).toVariantMap(false));
    require(!profileId.isEmpty(), settings.errorMessage());
    require(settings.saveCredential(profileId, QStringLiteral("test-only-secret")),
            settings.errorMessage());
    sceneforge::ai::AiGenerationController generation(&controller, &settings, &credentialStore);
    const QString taskId = generation.prepareTask(
        QStringLiteral("script_rewrite"), QStringLiteral("project"),
        controller.currentProjectId(), profileId, false, false, true,
        QStringLiteral("保持全部剧情事实，分别润色全剧的每个段落。"), 3);
    require(!taskId.isEmpty(), generation.errorMessage());

    const QVariantMap taskBeforeSend = controller.aiTask(taskId);
    const QString requestPreview = taskBeforeSend.value(QStringLiteral("requestText")).toString();
    require(server.request().isEmpty()
                && requestPreview.contains(firstOriginal)
                && requestPreview.contains(secondOriginal)
                && requestPreview.contains(thirdOriginal)
                && taskBeforeSend.value(QStringLiteral("systemInstruction")).toString()
                       .contains(QStringLiteral("sceneforge.script-block-rewrites.v1")),
            QStringLiteral("批量改写发送预览未包含全剧目标正文或稳定 ID 结构要求。"));

    bool taskFinished = false;
    QEventLoop wait;
    QObject::connect(&controller,
                     &sceneforge::project::ProjectController::aiGenerationTasksChanged,
                     &wait, [&] {
        if (controller.aiTask(taskId).value(QStringLiteral("status")).toString()
            == QStringLiteral("succeeded")) {
            taskFinished = true;
            wait.quit();
        }
    });
    require(generation.submitPreparedTask(taskId), generation.errorMessage());
    if (!taskFinished) {
        QTimer::singleShot(5000, &wait, &QEventLoop::quit);
        wait.exec();
    }
    const QByteArray request = server.request();
    const qsizetype bodyStart = request.indexOf("\r\n\r\n") + 4;
    const QJsonObject requestBody = QJsonDocument::fromJson(request.mid(bodyStart)).object();
    require(taskFinished && requestBody.value(QStringLiteral("n")).toInt() == 3
                && requestPreview.contains(firstBlockId)
                && requestPreview.contains(secondBlockId)
                && requestPreview.contains(thirdBlockId),
            QStringLiteral("批量改写服务请求缺少 1/3 候选数量或跨集稳定段落清单。"));

    QStringList returnedCandidates;
    int selectedIndex = -1;
    require(sceneforge::project::decodeScriptCandidates(
                controller.aiTask(taskId).value(QStringLiteral("candidateText")).toString(),
                &returnedCandidates, &selectedIndex)
                && returnedCandidates == expectedCandidates && selectedIndex == 0,
            QStringLiteral("全剧批量改写没有完整保存服务返回的多方案。"));
    QString selectedCandidate;
    require(sceneforge::project::encodeScriptCandidates(
                returnedCandidates, 1, &selectedCandidate),
            QStringLiteral("无法选择全剧第二个批量改写方案。"));
    require(controller.updateAiTaskCandidate(taskId, selectedCandidate),
            controller.errorMessage());
    require(controller.acceptAiTask(taskId), controller.errorMessage());
    require(controller.selectEpisode(firstEpisodeId), controller.errorMessage());
    require(controller.scriptText().contains(QStringLiteral("方案2："))
                && controller.scriptVersions().size() == 1
                && controller.scriptVersions().first().toMap()
                       .value(QStringLiteral("text")).toString().contains(firstOriginal),
            QStringLiteral("批量采纳没有为第一集写入所选方案并保留原稿。"));
    require(controller.selectEpisode(secondEpisodeId), controller.errorMessage());
    require(controller.scriptText().contains(QStringLiteral("方案2："))
                && controller.scriptVersions().size() == 1
                && controller.scriptVersions().first().toMap()
                       .value(QStringLiteral("text")).toString().contains(thirdOriginal),
            QStringLiteral("批量采纳没有为第二集写入所选方案并保留原稿。"));

    struct ScriptSnapshot final {
        QHash<QString, QString> textByBlockId;
        QHash<QString, int> versionCountByEpisodeId;
    };
    const auto snapshotScripts = [&controller, &firstEpisodeId, &secondEpisodeId] {
        ScriptSnapshot snapshot;
        for (const QString& episodeId : {firstEpisodeId, secondEpisodeId}) {
            require(controller.selectEpisode(episodeId), controller.errorMessage());
            snapshot.versionCountByEpisodeId.insert(episodeId,
                                                    controller.scriptVersions().size());
            for (const QVariant& value : controller.scriptBlocks()) {
                const QVariantMap block = value.toMap();
                snapshot.textByBlockId.insert(block.value(QStringLiteral("id")).toString(),
                                              block.value(QStringLiteral("text")).toString());
            }
        }
        return snapshot;
    };
    const QStringList transformOperations{
        QStringLiteral("script_compress"), QStringLiteral("script_expand"),
        QStringLiteral("script_polish"), QStringLiteral("script_style_adjust")};
    const QList<QPair<QString, QString>> transformTargets{
        {QStringLiteral("scene"), firstSceneId},
        {QStringLiteral("episode"), firstEpisodeId},
        {QStringLiteral("project"), controller.currentProjectId()}
    };
    for (const QString& operation : transformOperations) {
        for (const auto& target : transformTargets) {
            const ScriptSnapshot before = snapshotScripts();
            const QString taskId = generation.prepareTask(
                operation, target.first, target.second, profileId,
                false, false, true, QStringLiteral("保持未选中范围不变。"));
            require(!taskId.isEmpty(), generation.errorMessage());
            const QJsonObject taskManifest = QJsonDocument::fromJson(
                controller.aiTask(taskId).value(QStringLiteral("contextManifestJson"))
                    .toString().toUtf8()).object();
            const QJsonArray targetBlocks = taskManifest.value(
                QStringLiteral("targetScriptBlocks")).toArray();
            require(!targetBlocks.isEmpty(),
                    operation + QStringLiteral("未固定目标范围中的剧本段落。"));
            QJsonArray rewrittenBlocks;
            QHash<QString, QString> candidateTextByBlockId;
            QSet<QString> targetBlockIds;
            for (const QJsonValue& value : targetBlocks) {
                const QString blockId = value.toObject().value(
                    QStringLiteral("blockId")).toString();
                const QString candidateText = operation + QStringLiteral("：") + blockId;
                targetBlockIds.insert(blockId);
                candidateTextByBlockId.insert(blockId, candidateText);
                rewrittenBlocks.append(QJsonObject{
                    {QStringLiteral("blockId"), blockId},
                    {QStringLiteral("text"), candidateText}
                });
            }
            const QString candidate = QString::fromUtf8(QJsonDocument(QJsonObject{
                {QStringLiteral("format"), QStringLiteral("sceneforge.script-block-rewrites.v1")},
                {QStringLiteral("blocks"), rewrittenBlocks}
            }).toJson(QJsonDocument::Compact));
            require(controller.setAiTaskRunning(taskId), controller.errorMessage());
            require(controller.completeAiTask(taskId, candidate, {}), controller.errorMessage());
            require(snapshotScripts().textByBlockId == before.textByBlockId,
                    operation + QStringLiteral("候选返回时提前改写了正式剧本。"));
            require(controller.acceptAiTask(taskId), controller.errorMessage());
            const ScriptSnapshot after = snapshotScripts();
            require(after.textByBlockId.size() == before.textByBlockId.size(),
                    operation + QStringLiteral("改写时增删了目标范围外的段落。"));
            for (auto block = before.textByBlockId.cbegin();
                 block != before.textByBlockId.cend(); ++block) {
                const QString expectedText = targetBlockIds.contains(block.key())
                    ? candidateTextByBlockId.value(block.key()) : block.value();
                require(after.textByBlockId.value(block.key()) == expectedText,
                        operation + QStringLiteral(" / ") + target.first
                            + QStringLiteral("越界改写或漏写目标段落。"));
            }
            for (const QString& episodeId : {firstEpisodeId, secondEpisodeId}) {
                const bool affected = target.first == QStringLiteral("project")
                    || episodeId == firstEpisodeId;
                require(after.versionCountByEpisodeId.value(episodeId)
                            == before.versionCountByEpisodeId.value(episodeId)
                                   + (affected ? 1 : 0),
                        operation + QStringLiteral("没有仅为受影响剧集保存原稿版本。"));
            }
        }
    }
}

void verifyScopedScriptContinuationPlacementAndStaleness()
{
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建剧本局部续写测试目录。"));
    sceneforge::project::ProjectController controller;
    require(controller.setLibraryRoot(temporaryDirectory.path()), controller.errorMessage());
    require(controller.createProject(QStringLiteral("局部剧本续写"), {},
                                     QStringLiteral("series")),
            controller.errorMessage());
    const QString episodeId = controller.currentEpisodeId();
    require(controller.createScene(), controller.errorMessage());
    const QString firstSceneId = controller.scenes().first().toMap()
                                     .value(QStringLiteral("id")).toString();
    require(controller.createScene(), controller.errorMessage());
    const QString emptySceneId = controller.scenes().last().toMap()
                                     .value(QStringLiteral("id")).toString();
    require(controller.createScene(), controller.errorMessage());
    const QString lastSceneId = controller.scenes().last().toMap()
                                    .value(QStringLiteral("id")).toString();

    const QString firstBlockId = controller.scriptBlocks().first().toMap()
                                     .value(QStringLiteral("id")).toString();
    const QString firstBlockText = QStringLiteral("林澈：我先把门锁上。\n");
    require(controller.setScriptBlockScene(firstBlockId, firstSceneId),
            controller.errorMessage());
    require(controller.updateScriptBlock(firstBlockId, QStringLiteral("dialogue"), firstBlockText),
            controller.errorMessage());
    require(controller.createScriptBlock(QStringLiteral("action"), lastSceneId),
            controller.errorMessage());
    const QString secondSceneFirstBlockId = controller.scriptBlocks().last().toMap()
                                                .value(QStringLiteral("id")).toString();
    const QString secondSceneFirstText = QStringLiteral("走廊的灯闪了两下。\n");
    require(controller.updateScriptBlock(secondSceneFirstBlockId, QStringLiteral("action"),
                                          secondSceneFirstText),
            controller.errorMessage());
    require(controller.createScriptBlock(QStringLiteral("dialogue"), lastSceneId),
            controller.errorMessage());
    const QString secondSceneLastBlockId = controller.scriptBlocks().last().toMap()
                                               .value(QStringLiteral("id")).toString();
    const QString secondSceneLastText = QStringLiteral("林澈：有人在后面。\n");
    require(controller.updateScriptBlock(secondSceneLastBlockId, QStringLiteral("dialogue"),
                                          secondSceneLastText),
            controller.errorMessage());

    MockHttpServer server(200, QByteArrayLiteral("{}"));
    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settings(&credentialStore);
    const QString profileId = settings.upsertProfile(profileFor(server).toVariantMap(false));
    require(!profileId.isEmpty(), settings.errorMessage());
    require(settings.saveCredential(profileId, QStringLiteral("test-only-secret")),
            settings.errorMessage());
    sceneforge::ai::AiGenerationController generation(&controller, &settings, &credentialStore);
    const auto prepareContinuation = [&generation, &controller, &profileId](
                                         const QString& targetType,
                                         const QString& targetId) {
        const QString taskId = generation.prepareTask(
            QStringLiteral("script_continue"), targetType, targetId, profileId,
            false, false, true, QStringLiteral("保持因果并向前续写。"));
        require(!taskId.isEmpty(), generation.errorMessage());
        require(controller.setAiTaskRunning(taskId), controller.errorMessage());
        return taskId;
    };
    const auto completeAndAccept = [&controller, &prepareContinuation](
                                       const QString& targetType,
                                       const QString& targetId,
                                       const QString& candidate) {
        const QString taskId = prepareContinuation(targetType, targetId);
        require(controller.completeAiTask(taskId, candidate, {}), controller.errorMessage());
        const QString beforeAccept = controller.scriptText();
        require(controller.acceptAiTask(taskId), controller.errorMessage());
        require(controller.scriptText() != beforeAccept,
                QStringLiteral("局部续写确认后未添加剧本内容。"));
    };

    completeAndAccept(QStringLiteral("script_block"), firstBlockId,
                      QStringLiteral("紧接对白的续写。\n"));
    QVariantList blocks = controller.scriptBlocks();
    require(blocks.size() == 4
                && blocks.at(0).toMap().value(QStringLiteral("id")).toString() == firstBlockId
                && blocks.at(0).toMap().value(QStringLiteral("text")).toString() == firstBlockText
                && blocks.at(1).toMap().value(QStringLiteral("text")).toString()
                       == QStringLiteral("紧接对白的续写。\n")
                && blocks.at(1).toMap().value(QStringLiteral("sceneId")).toString()
                       == firstSceneId
                && blocks.at(2).toMap().value(QStringLiteral("id")).toString()
                       == secondSceneFirstBlockId,
            QStringLiteral("对白段落续写没有紧接目标追加，或改变了既有段落顺序/身份。"));

    completeAndAccept(QStringLiteral("scene"), firstSceneId,
                      QStringLiteral("第一场末尾续写。\n"));
    blocks = controller.scriptBlocks();
    require(blocks.at(2).toMap().value(QStringLiteral("text")).toString()
                    == QStringLiteral("第一场末尾续写。\n")
                && blocks.at(2).toMap().value(QStringLiteral("sceneId")).toString()
                       == firstSceneId
                && blocks.at(3).toMap().value(QStringLiteral("id")).toString()
                       == secondSceneFirstBlockId,
            QStringLiteral("场次续写没有留在目标场次末尾，或越过后续场次内容。"));

    completeAndAccept(QStringLiteral("scene"), emptySceneId,
                      QStringLiteral("空场次续写。\n"));
    blocks = controller.scriptBlocks();
    require(blocks.at(3).toMap().value(QStringLiteral("text")).toString()
                    == QStringLiteral("空场次续写。\n")
                && blocks.at(3).toMap().value(QStringLiteral("sceneId")).toString()
                       == emptySceneId
                && blocks.at(4).toMap().value(QStringLiteral("id")).toString()
                       == secondSceneFirstBlockId,
            QStringLiteral("空场次续写没有插入后续场次之前。"));

    completeAndAccept(QStringLiteral("episode"), episodeId,
                      QStringLiteral("本集末尾续写。\n"));
    blocks = controller.scriptBlocks();
    require(blocks.last().toMap().value(QStringLiteral("text")).toString()
                    == QStringLiteral("本集末尾续写。\n"),
            QStringLiteral("单集续写没有追加到目标剧集末尾。"));

    const QString staleTaskId = prepareContinuation(QStringLiteral("script_block"), firstBlockId);
    require(controller.completeAiTask(staleTaskId, QStringLiteral("过期续写候选。"), {}),
            controller.errorMessage());
    const QString userEdit = QStringLiteral("用户后来修改的门锁对白。\n");
    require(controller.updateScriptBlock(firstBlockId, QStringLiteral("dialogue"), userEdit),
            controller.errorMessage());
    require(!controller.acceptAiTask(staleTaskId),
            QStringLiteral("目标对白变化后仍采纳了过期续写候选。"));
    controller.clearError();
    require(controller.scriptText().contains(userEdit)
                && !controller.scriptText().contains(QStringLiteral("过期续写候选。")),
            QStringLiteral("拒绝过期局部续写时未保留用户修改，或写入了过期候选。"));

    const QString missingContextTask = generation.prepareTask(
        QStringLiteral("script_continue"), QStringLiteral("scene"), firstSceneId,
        profileId, false, false, false, QStringLiteral("没有剧本正文上下文。"));
    require(missingContextTask.isEmpty(),
            QStringLiteral("没有目标剧本正文时仍允许创建续写任务。"));
    generation.clearError();
}

void verifySingleCandidateSceneReviewEnvelope()
{
    const QByteArray responseBody = R"({
        "choices": [{"message": {"role": "assistant", "content": "候选场景草稿。"}}],
        "usage": {"prompt_tokens": 12, "completion_tokens": 5}
    })";
    MockHttpServer server(200, responseBody);
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建场景生成测试目录。"));

    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settingsController(&credentialStore);
    const sceneforge::ai::AiServiceProfile profile = profileFor(server);
    const QString profileId = settingsController.upsertProfile(profile.toVariantMap(false));
    require(!profileId.isEmpty(), QStringLiteral("场景生成服务配置失败：")
                                      + settingsController.errorMessage());
    require(settingsController.saveCredential(profileId, QStringLiteral("test-only-secret")),
            QStringLiteral("场景生成凭据保存失败：") + settingsController.errorMessage());

    sceneforge::project::ProjectController projectController;
    require(projectController.setLibraryRoot(
                QDir(temporaryDirectory.path()).filePath(QStringLiteral("作品库"))),
            QStringLiteral("设置场景生成作品库失败：") + projectController.errorMessage());
    require(projectController.createProject(QStringLiteral("单候选场景测试"), QString()),
            QStringLiteral("创建场景生成作品失败：") + projectController.errorMessage());
    require(projectController.createScene(),
            QStringLiteral("创建测试场次失败：") + projectController.errorMessage());
    const QString sceneId = projectController.scenes().first().toMap()
                                .value(QStringLiteral("id")).toString();
    sceneforge::ai::AiGenerationController generationController(
        &projectController, &settingsController, &credentialStore);
    const QString taskId = generationController.prepareTask(
        QStringLiteral("script_generate"), QStringLiteral("scene"), sceneId,
        profileId, false, false, false, QStringLiteral("生成场景。"));
    require(!taskId.isEmpty(), generationController.errorMessage());
    QEventLoop wait;
    bool taskFinished = false;
    QObject::connect(&projectController,
                     &sceneforge::project::ProjectController::aiGenerationTasksChanged,
                     &wait, [&] {
        if (projectController.aiTask(taskId).value(QStringLiteral("status")).toString()
            == QStringLiteral("succeeded")) {
            taskFinished = true;
            wait.quit();
        }
    });
    require(generationController.submitPreparedTask(taskId), generationController.errorMessage());
    if (!taskFinished) {
        QTimer::singleShot(5000, &wait, &QEventLoop::quit);
        wait.exec();
    }
    const QVariantMap task = projectController.aiTask(taskId);
    QStringList candidates;
    int selectedIndex = -1;
    require(taskFinished
                && sceneforge::project::decodeScriptCandidates(
                    task.value(QStringLiteral("candidateText")).toString(),
                    &candidates, &selectedIndex)
                && candidates == QStringList{QStringLiteral("候选场景草稿。")}
                && selectedIndex == 0
                && task.value(QStringLiteral("contextManifestJson")).toString()
                       .contains(QStringLiteral("\"candidateCount\":1"))
                && task.value(QStringLiteral("systemInstruction")).toString()
                       .contains(QStringLiteral("角色目标"))
                && projectController.scriptText().isEmpty(),
            QStringLiteral("单候选场景没有保留审核状态所需的候选信封，或提前改写了剧本。"));
}

void verifyScriptBlockGenerationReplacesSelectedTarget()
{
    MockHttpServer server(200, QByteArrayLiteral("{}"));
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建段落生成测试目录。"));

    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settingsController(&credentialStore);
    const sceneforge::ai::AiServiceProfile profile = profileFor(server);
    const QString profileId = settingsController.upsertProfile(profile.toVariantMap(false));
    require(!profileId.isEmpty(), settingsController.errorMessage());
    require(settingsController.saveCredential(profileId, QStringLiteral("test-only-secret")),
            settingsController.errorMessage());

    sceneforge::project::ProjectController projectController;
    require(projectController.setLibraryRoot(temporaryDirectory.path()),
            projectController.errorMessage());
    require(projectController.createProject(QStringLiteral("段落生成目标测试"), {}),
            projectController.errorMessage());
    const QVariantList initialBlocks = projectController.scriptBlocks();
    require(!initialBlocks.isEmpty(), QStringLiteral("测试作品没有初始剧本段落。"));
    const QString blockId = initialBlocks.first().toMap()
                                .value(QStringLiteral("id")).toString();
    const QString originalText = QStringLiteral("顾遥：不要走。你还有话没说完。\n");
    require(projectController.updateScriptBlock(
                blockId, QStringLiteral("dialogue"), originalText),
            projectController.errorMessage());

    sceneforge::ai::AiGenerationController generationController(
        &projectController, &settingsController, &credentialStore);
    const QString taskId = generationController.prepareTask(
        QStringLiteral("script_generate"), QStringLiteral("script_block"), blockId,
        profileId, false, false, true, QStringLiteral("重写这段对白。"));
    require(!taskId.isEmpty(), generationController.errorMessage());
    const QVariantMap preparedTask = projectController.aiTask(taskId);
    require(preparedTask.value(QStringLiteral("requestText")).toString()
                    .contains(originalText.trimmed())
                && projectController.scriptBlocks().first().toMap()
                       .value(QStringLiteral("text")).toString() == originalText
                && server.request().isEmpty(),
            QStringLiteral("段落生成预览未包含目标原文，或准备时改写/发送了正式内容。"));
    require(projectController.setAiTaskRunning(taskId), projectController.errorMessage());
    const QString generatedText = QStringLiteral("顾遥：留下来。我们一起把故事说完。\n");
    require(projectController.completeAiTask(taskId, generatedText, {}),
            projectController.errorMessage());
    require(projectController.scriptBlocks().first().toMap()
                .value(QStringLiteral("text")).toString() == originalText,
            QStringLiteral("生成候选返回时提前改写了所选正式段落。"));
    require(projectController.acceptAiTask(taskId), projectController.errorMessage());

    const QVariantList acceptedBlocks = projectController.scriptBlocks();
    require(acceptedBlocks.size() == initialBlocks.size()
                && acceptedBlocks.first().toMap().value(QStringLiteral("id")).toString()
                       == blockId
                && acceptedBlocks.first().toMap().value(QStringLiteral("blockType")).toString()
                       == QStringLiteral("dialogue")
                && acceptedBlocks.first().toMap().value(QStringLiteral("text")).toString()
                       == generatedText
                && projectController.scriptVersions().size() == 1
                && projectController.scriptVersions().first().toMap()
                       .value(QStringLiteral("text")).toString() == originalText,
            QStringLiteral("确认段落生成后没有替换指定段落、保留其语义类型和原稿版本。"));

    require(projectController.createScene(), projectController.errorMessage());
    const QString firstSceneId = projectController.scenes().first().toMap()
                                     .value(QStringLiteral("id")).toString();
    require(projectController.createScene(), projectController.errorMessage());
    const QString secondSceneId = projectController.scenes().last().toMap()
                                      .value(QStringLiteral("id")).toString();
    require(projectController.setScriptBlockScene(blockId, firstSceneId),
            projectController.errorMessage());
    for (const QString& operation : {QStringLiteral("script_generate"),
                                     QStringLiteral("script_rewrite")}) {
        for (const QString& change : {QStringLiteral("text"), QStringLiteral("type"),
                                      QStringLiteral("scene")}) {
            const QString staleTaskId = generationController.prepareTask(
                operation, QStringLiteral("script_block"), blockId, profileId,
                false, false, true, QStringLiteral("为当前段落提出新的候选。"));
            require(!staleTaskId.isEmpty(), generationController.errorMessage());
            require(projectController.setAiTaskRunning(staleTaskId)
                        && projectController.completeAiTask(
                            staleTaskId, QStringLiteral("不应覆盖后续修改的旧候选。"), {}),
                    projectController.errorMessage());
            const QVariantMap currentBlock = projectController.scriptBlocks().first().toMap();
            if (change == QStringLiteral("scene")) {
                const QString newSceneId = currentBlock.value(QStringLiteral("sceneId")).toString()
                        == firstSceneId ? secondSceneId : firstSceneId;
                require(projectController.setScriptBlockScene(blockId, newSceneId),
                        projectController.errorMessage());
            } else {
                const QString currentType = currentBlock.value(QStringLiteral("blockType")).toString();
                const QString newType = change == QStringLiteral("type")
                    ? (currentType == QStringLiteral("dialogue") ? QStringLiteral("action")
                                                                 : QStringLiteral("dialogue"))
                    : currentType;
                const QString newText = currentBlock.value(QStringLiteral("text")).toString()
                    + (change == QStringLiteral("text") ? QStringLiteral("用户的后续修改。")
                                                         : QString());
                require(projectController.updateScriptBlock(blockId, newType, newText),
                        projectController.errorMessage());
            }
            const QVariantList editedBlocks = projectController.scriptBlocks();
            const QVariantList preservedVersions = projectController.scriptVersions();
            require(!projectController.acceptAiTask(staleTaskId)
                        && projectController.scriptBlocks() == editedBlocks
                        && projectController.scriptVersions() == preservedVersions
                        && projectController.aiTask(staleTaskId).value(QStringLiteral("status"))
                               .toString() == QStringLiteral("succeeded"),
                    operation + QStringLiteral("在目标的 ") + change
                        + QStringLiteral(" 变化后仍采纳旧候选或产生了部分写入。"));
            projectController.clearError();
            require(!projectController.saveAiTaskCandidateAsScriptVersion(staleTaskId)
                        && projectController.scriptVersions() == preservedVersions,
                    operation + QStringLiteral("在目标的 ") + change
                        + QStringLiteral(" 变化后仍另存了过期候选版本。"));
            projectController.clearError();
        }
    }
}

void verifyGenerationConfirmationAndCandidateFlow()
{
    const QByteArray responseBody = R"({
        "choices": [
            {"message": {"role": "assistant", "content": "剧本候选第一版。"}},
            {"message": {"role": "assistant", "content": "剧本候选第二版。"}},
            {"message": {"role": "assistant", "content": "剧本候选第三版。"}}
        ],
        "usage": {"prompt_tokens": 20, "completion_tokens": 7}
    })";
    MockHttpServer server(200, responseBody);
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建 AI 生成测试目录。"));

    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settingsController(&credentialStore);
    const sceneforge::ai::AiServiceProfile profile = profileFor(server);
    const QString profileId = settingsController.upsertProfile(profile.toVariantMap(false));
    require(!profileId.isEmpty(), QStringLiteral("服务配置失败：")
                                      + settingsController.errorMessage());
    require(settingsController.saveCredential(profileId, QStringLiteral("test-only-secret")),
            QStringLiteral("凭据保存失败：") + settingsController.errorMessage());

    sceneforge::project::ProjectController projectController;
    require(projectController.setLibraryRoot(
                QDir(temporaryDirectory.path()).filePath(QStringLiteral("作品库"))),
            QStringLiteral("设置测试作品库失败：") + projectController.errorMessage());
    require(projectController.createProject(QStringLiteral("生成候选测试"),
                                            QStringLiteral("不可发送的私密简报。")),
            QStringLiteral("创建测试作品失败：") + projectController.errorMessage());
    const QString episodeId = projectController.currentEpisodeId();
    sceneforge::ai::AiGenerationController generationController(
        &projectController, &settingsController, &credentialStore);

    const QString taskId = generationController.prepareTask(
        QStringLiteral("script_generate"), QStringLiteral("episode"), episodeId,
        profileId, false, false, false, QStringLiteral("只写一场短剧。"), 3);
    require(!taskId.isEmpty(), generationController.errorMessage());
    require(server.request().isEmpty(),
            QStringLiteral("仅准备发送预览时不应提交 HTTP 请求。"));
    QVariantMap task = projectController.aiTask(taskId);
    require(task.value(QStringLiteral("status")).toString()
                == QStringLiteral("awaiting_confirmation")
                && task.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("只写一场短剧。")),
            QStringLiteral("待发送任务没有持久化用户可见请求预览。"));

    const QString confirmedContent = QStringLiteral("这段用户修改后的确切发送内容；不发送简报。");
    require(generationController.updatePreparedRequest(
                taskId, task.value(QStringLiteral("systemInstruction")).toString(),
                confirmedContent), generationController.errorMessage());
    bool taskFinished = false;
    QEventLoop wait;
    QObject::connect(&projectController,
                     &sceneforge::project::ProjectController::aiGenerationTasksChanged,
                     &wait, [&] {
        if (projectController.aiTask(taskId).value(QStringLiteral("status")).toString()
            == QStringLiteral("succeeded")) {
            taskFinished = true;
            wait.quit();
        }
    });
    require(generationController.submitPreparedTask(taskId),
            generationController.errorMessage());
    if (!taskFinished) {
        QTimer::singleShot(5000, &wait, &QEventLoop::quit);
        wait.exec();
    }
    require(taskFinished, QStringLiteral("AI 生成控制器没有保存模拟服务返回的候选。"));
    const QByteArray request = server.request();
    const qsizetype bodyStart = request.indexOf("\r\n\r\n") + 4;
    const QJsonObject requestBodyObject = QJsonDocument::fromJson(request.mid(bodyStart)).object();
    const QString sentContent = requestBodyObject.value(QStringLiteral("messages")).toArray()
                                    .at(1).toObject()
                                    .value(QStringLiteral("content")).toString();
    require(sentContent == confirmedContent,
            QStringLiteral("实际发送内容与用户确认的请求预览不一致。"));
    require(!sentContent.contains(QStringLiteral("不可发送的私密简报")),
            QStringLiteral("用户移除的简报内容仍被发送。"));
    require(requestBodyObject.value(QStringLiteral("n")).toInt() == 3,
            QStringLiteral("生成任务没有发送确认的三个候选数量。"));
    require(projectController.scriptText().isEmpty(),
            QStringLiteral("AI 返回候选时提前改写了正式剧本。"));
    task = projectController.aiTask(taskId);
    QStringList savedCandidates;
    int selectedCandidateIndex = -1;
    require(sceneforge::project::decodeScriptCandidates(
                task.value(QStringLiteral("candidateText")).toString(),
                &savedCandidates, &selectedCandidateIndex)
                && savedCandidates.size() == 3 && selectedCandidateIndex == 0
                && task.value(QStringLiteral("status")).toString()
                       == QStringLiteral("succeeded"),
            QStringLiteral("生成候选或任务状态没有保存。"));
    require(projectController.saveAiTaskCandidateAsScriptVersion(taskId),
            QStringLiteral("独立候选版本保存失败：") + projectController.errorMessage());
    require(projectController.scriptText().isEmpty()
                && projectController.scriptVersions().size() == 1
                && projectController.scriptVersions().first().toMap()
                       .value(QStringLiteral("versionType")).toString()
                       == QStringLiteral("generated_candidate")
                && projectController.scriptVersions().first().toMap()
                       .value(QStringLiteral("text")).toString()
                       == QStringLiteral("剧本候选第一版。"),
            QStringLiteral("另存 AI 候选为独立版本时改变了正式稿，或版本内容错误。"));
    require(projectController.saveAiTaskCandidatesAsScriptVersions(taskId),
            QStringLiteral("批量另存其余候选版本失败：") + projectController.errorMessage());
    QSet<QString> savedCandidateTexts;
    for (const QVariant& version : projectController.scriptVersions()) {
        const QVariantMap item = version.toMap();
        if (item.value(QStringLiteral("versionType")).toString()
            == QStringLiteral("generated_candidate")) {
            savedCandidateTexts.insert(item.value(QStringLiteral("text")).toString());
        }
    }
    QSet<QString> expectedCandidateTexts;
    for (const QString& candidate : savedCandidates) {
        expectedCandidateTexts.insert(candidate);
    }
    require(savedCandidateTexts == expectedCandidateTexts
                && projectController.scriptVersions().size() == 3
                && projectController.scriptText().isEmpty(),
            QStringLiteral("批量另存候选没有创建全部独立版本，或改写了正式剧本。"));
    require(!projectController.saveAiTaskCandidatesAsScriptVersions(taskId)
                && projectController.scriptVersions().size() == 3,
            QStringLiteral("重复批量另存生成了重复版本。"));
    projectController.clearError();
    const QByteArray taskJson = QJsonDocument::fromVariant(
        projectController.aiGenerationTasks()).toJson();
    require(!taskJson.contains("test-only-secret"),
            QStringLiteral("服务凭据泄漏到了作品任务记录。"));
    const QString cancelledTaskId = generationController.prepareTask(
        QStringLiteral("script_generate"), QStringLiteral("episode"), episodeId,
        profileId, false, false, false, QStringLiteral("取消测试。"));
    require(!cancelledTaskId.isEmpty(), generationController.errorMessage());
    const QByteArray requestBeforeCancel = server.request();
    require(generationController.cancelTask(cancelledTaskId), generationController.errorMessage());
    require(server.request() == requestBeforeCancel
                && projectController.aiTask(cancelledTaskId)
                       .value(QStringLiteral("status")).toString()
                       == QStringLiteral("cancelled"),
            QStringLiteral("发送确认前取消仍发送了请求，或未记录取消状态。"));

    const QString projectPath = projectController.currentProjectPath();
    require(projectController.closeProject(), projectController.errorMessage());
    require(projectController.openProject(projectPath), projectController.errorMessage());
    task = projectController.aiTask(taskId);
    QStringList restoredCandidates;
    int restoredSelection = -1;
    require(sceneforge::project::decodeScriptCandidates(
                task.value(QStringLiteral("candidateText")).toString(),
                &restoredCandidates, &restoredSelection)
                && restoredCandidates == savedCandidates && restoredSelection == 0
                && task.value(QStringLiteral("status")).toString()
                       == QStringLiteral("succeeded")
                && projectController.scriptText().isEmpty()
                && projectController.scriptVersions().size() == 3
                && projectController.scriptVersions().first().toMap()
                       .value(QStringLiteral("text")).toString()
                       == QStringLiteral("剧本候选第一版。")
                && QJsonDocument::fromJson(task.value(
                       QStringLiteral("contextManifestJson")).toString().toUtf8())
                       .object().value(QStringLiteral("savedCandidateVersions")).toArray()
                       .size() == 3
                && projectController.aiTask(cancelledTaskId)
                       .value(QStringLiteral("status")).toString()
                       == QStringLiteral("cancelled"),
            QStringLiteral("重新打开作品后候选没有恢复，或尚未确认的候选写入了正式剧本。"));
    const QString invalidCandidatesJson = QStringLiteral(
        "{\"format\":\"sceneforge.script-candidates.v1\",\"selectedIndex\":4,"
        "\"items\":[\"无效选择\"]}");
    require(projectController.updateAiTaskCandidate(taskId, invalidCandidatesJson),
            projectController.errorMessage());
    require(!projectController.acceptAiTask(taskId) && projectController.scriptText().isEmpty(),
            QStringLiteral("无效的候选选择被采纳，或错误修改正式剧本。"));
    QString selectedCandidatesJson;
    require(sceneforge::project::encodeScriptCandidates(savedCandidates, 1,
                                                         &selectedCandidatesJson),
            QStringLiteral("无法保存选中的第二个剧本候选。"));
    require(projectController.updateAiTaskCandidate(taskId, selectedCandidatesJson),
            projectController.errorMessage());
    require(projectController.acceptAiTask(taskId), projectController.errorMessage());
    require(projectController.scriptText() == QStringLiteral("剧本候选第二版。")
                && projectController.aiTask(taskId).value(QStringLiteral("status")).toString()
                       == QStringLiteral("accepted"),
            QStringLiteral("用户确认后未将候选写入剧本并记录确认状态。"));
    const QString acceptedPath = projectController.currentProjectPath();
    require(projectController.closeProject(), projectController.errorMessage());
    require(projectController.openProject(acceptedPath), projectController.errorMessage());
    require(projectController.scriptText() == QStringLiteral("剧本候选第二版。")
                && projectController.aiTask(taskId).value(QStringLiteral("status")).toString()
                       == QStringLiteral("accepted"),
            QStringLiteral("已确认的剧本和 AI 任务状态没有在重开后恢复。"));
    QString blockId;
    for (const QVariant& value : projectController.scriptBlocks()) {
        const QVariantMap block = value.toMap();
        if (block.value(QStringLiteral("text")).toString()
            == QStringLiteral("剧本候选第二版。")) {
            blockId = block.value(QStringLiteral("id")).toString();
            break;
        }
    }
    require(!blockId.isEmpty(), QStringLiteral("无法定位用于改写保护测试的剧本段落。"));
    require(projectController.updateScriptBlock(
                blockId, QStringLiteral("dialogue"), QStringLiteral("剧本候选第二版。")),
            projectController.errorMessage());
    const QStringList rewriteOperations{
        QStringLiteral("script_compress"), QStringLiteral("script_expand"),
        QStringLiteral("script_polish"), QStringLiteral("script_style_adjust")};
    QString lastTransformText;
    QString lastTransformSourceText;
    for (const QString& operation : rewriteOperations) {
        const QString previousText = projectController.scriptText();
        const qsizetype previousVersionCount = projectController.scriptVersions().size();
        const QString transformTaskId = generationController.prepareTask(
            operation, QStringLiteral("script_block"), blockId, profileId,
            false, false, true, QStringLiteral("保留既有剧情事实。"), 3);
        require(!transformTaskId.isEmpty(), generationController.errorMessage());
        const QVariantMap transformTask = projectController.aiTask(transformTaskId);
        require(transformTask.value(QStringLiteral("operation")).toString() == operation
                    && transformTask.value(QStringLiteral("status")).toString()
                           == QStringLiteral("awaiting_confirmation")
                    && !transformTask.value(QStringLiteral("systemInstruction")).toString().isEmpty(),
                QStringLiteral("段落改写操作没有生成待确认的专用任务。"));
        require(projectController.setAiTaskRunning(transformTaskId),
                projectController.errorMessage());
        const QStringList transformCandidates{
            operation + QStringLiteral(" 候选一。\n"),
            operation + QStringLiteral(" 候选二。\n"),
            operation + QStringLiteral(" 候选三。\n")};
        QString candidateEnvelope;
        require(sceneforge::project::encodeScriptCandidates(transformCandidates, 0,
                                                             &candidateEnvelope),
                QStringLiteral("无法编码段落转换候选。"));
        require(projectController.completeAiTask(transformTaskId, candidateEnvelope, {}),
                projectController.errorMessage());
        require(projectController.scriptText() == previousText,
                QStringLiteral("段落改写候选在确认前改变了正式剧本。"));
        require(sceneforge::project::encodeScriptCandidates(transformCandidates, 2,
                                                             &candidateEnvelope),
                QStringLiteral("无法选择第三个段落转换候选。"));
        require(projectController.updateAiTaskCandidate(transformTaskId, candidateEnvelope),
                projectController.errorMessage());
        const QString acceptedTransformText = transformCandidates.at(2);
        require(projectController.acceptAiTask(transformTaskId),
                projectController.errorMessage());
        const QVariantList transformVersions = projectController.scriptVersions();
        require(projectController.scriptText() == acceptedTransformText
                    && transformVersions.size() == previousVersionCount + 1
                    && transformVersions.last().toMap()
                           .value(QStringLiteral("versionType")).toString()
                           == QStringLiteral("user_edit")
                    && transformVersions.last().toMap().value(QStringLiteral("text")).toString()
                           == previousText,
                operation + QStringLiteral("确认后未替换指定段落，或未保留原稿版本。"));
        lastTransformSourceText = previousText;
        lastTransformText = acceptedTransformText;
    }
    const QVariantList preservedVersions = projectController.scriptVersions();
    require(!preservedVersions.isEmpty()
                && preservedVersions.last().toMap().value(QStringLiteral("versionType")).toString()
                       == QStringLiteral("user_edit")
                && preservedVersions.last().toMap().value(QStringLiteral("text")).toString()
                       == lastTransformSourceText,
            QStringLiteral("采纳覆盖式 AI 改写后没有保留最近的正式原稿版本。"));
    const QString multiRewriteTaskId = generationController.prepareTask(
        QStringLiteral("script_rewrite"), QStringLiteral("script_block"), blockId,
        profileId, false, false, true, QStringLiteral("改写这句对白，保持事实。"), 3);
    require(!multiRewriteTaskId.isEmpty(), generationController.errorMessage());
    require(projectController.setAiTaskRunning(multiRewriteTaskId),
            projectController.errorMessage());
    const QStringList rewriteCandidates{
        QStringLiteral("改写候选第一版。"), QStringLiteral("改写候选第二版。"),
        QStringLiteral("改写候选第三版。")};
    QString rewriteCandidatesJson;
    require(sceneforge::project::encodeScriptCandidates(rewriteCandidates, 0,
                                                         &rewriteCandidatesJson),
            QStringLiteral("无法编码剧本改写候选。"));
    require(projectController.completeAiTask(multiRewriteTaskId, rewriteCandidatesJson, {}),
            projectController.errorMessage());
    require(sceneforge::project::encodeScriptCandidates(rewriteCandidates, 2,
                                                         &rewriteCandidatesJson),
            QStringLiteral("无法选择第三个剧本改写候选。"));
    require(projectController.updateAiTaskCandidate(multiRewriteTaskId,
                                                     rewriteCandidatesJson),
            projectController.errorMessage());
    require(projectController.acceptAiTask(multiRewriteTaskId),
            projectController.errorMessage());
    require(projectController.scriptText() == QStringLiteral("改写候选第三版。")
                && projectController.scriptVersions().last().toMap()
                       .value(QStringLiteral("text")).toString()
                       == lastTransformText,
            QStringLiteral("选定的对白改写候选没有被应用，或原稿未保留为独立版本。"));
    const QString combinedTaskId = generationController.prepareTask(
        QStringLiteral("script_rewrite"), QStringLiteral("script_block"), blockId,
        profileId, false, false, true, QStringLiteral("组合两个段落。"), 3);
    require(!combinedTaskId.isEmpty(), generationController.errorMessage());
    require(projectController.setAiTaskRunning(combinedTaskId),
            projectController.errorMessage());
    const QStringList combinedCandidates{
        QStringLiteral("甲一\n\n甲二"), QStringLiteral("乙一\n\n乙二"),
        QStringLiteral("丙一\n\n丙二")};
    QString combinedCandidateJson;
    require(sceneforge::project::encodeScriptCandidates(combinedCandidates, 0,
                                                         &combinedCandidateJson),
            QStringLiteral("无法编码段落组合候选。"));
    require(projectController.completeAiTask(combinedTaskId, combinedCandidateJson, {}),
            projectController.errorMessage());
    require(sceneforge::project::encodeScriptCandidates(
                combinedCandidates, 2, &combinedCandidateJson, nullptr,
                QStringLiteral("丙一\n\n乙二")),
            QStringLiteral("无法编码用户组合后的采用版本。"));
    require(projectController.updateAiTaskCandidate(combinedTaskId, combinedCandidateJson),
            projectController.errorMessage());
    const QString preAcceptScript = projectController.scriptText();
    require(preAcceptScript == QStringLiteral("改写候选第三版。")
                && projectController.acceptAiTask(combinedTaskId)
                && projectController.scriptText() == QStringLiteral("丙一\n\n乙二"),
            QStringLiteral("合并候选在确认前修改了正式稿，或确认后没有应用组合稿。"));
    const QString combinedProjectPath = projectController.currentProjectPath();
    require(projectController.closeProject(), projectController.errorMessage());
    require(projectController.openProject(combinedProjectPath), projectController.errorMessage());
    QStringList restoredCombinedCandidates;
    int restoredCombinedSelection = -1;
    QString restoredAcceptedText;
    require(sceneforge::project::decodeScriptCandidates(
                projectController.aiTask(combinedTaskId)
                    .value(QStringLiteral("candidateText")).toString(),
                &restoredCombinedCandidates, &restoredCombinedSelection, nullptr,
                &restoredAcceptedText)
                && restoredAcceptedText == QStringLiteral("丙一\n\n乙二")
                && restoredCombinedCandidates == combinedCandidates
                && restoredCombinedSelection == 2
                && projectController.scriptText() == QStringLiteral("丙一\n\n乙二"),
            QStringLiteral("重开作品后多候选组合稿、原候选或选择没有恢复。"));
    const QVariantMap rewriteContext = projectController.aiContextSnapshot(
        QStringLiteral("script_block"), blockId, false, false, true);
    const QVariantMap rewriteTaskValues{
        {QStringLiteral("operation"), QStringLiteral("script_rewrite")},
        {QStringLiteral("targetType"), QStringLiteral("script_block")},
        {QStringLiteral("targetId"), blockId},
        {QStringLiteral("targetTitle"), QStringLiteral("剧本段落")},
        {QStringLiteral("serviceId"), profileId},
        {QStringLiteral("serviceName"), profile.name},
        {QStringLiteral("endpoint"), profile.endpoint},
        {QStringLiteral("model"), profile.model},
        {QStringLiteral("contextManifestJson"), rewriteContext.value(
             QStringLiteral("contextManifestJson"))},
        {QStringLiteral("systemInstruction"), QStringLiteral("只返回改写段落。")},
        {QStringLiteral("requestText"), QStringLiteral("改写选中段落。")}
    };
    const QString rewriteTaskId = projectController.prepareAiTask(rewriteTaskValues);
    require(!rewriteTaskId.isEmpty(), projectController.errorMessage());
    require(projectController.setAiTaskRunning(rewriteTaskId), projectController.errorMessage());
    require(projectController.completeAiTask(rewriteTaskId, QStringLiteral("AI 改写版。"), {}),
            projectController.errorMessage());
    require(projectController.updateScriptBlock(blockId, QStringLiteral("unstructured_text"),
                                                QStringLiteral("用户后来修改的正式段落。")),
            projectController.errorMessage());
    const int versionCountBeforeStaleSave = projectController.scriptVersions().size();
    require(!projectController.saveAiTaskCandidateAsScriptVersion(rewriteTaskId)
                && projectController.scriptVersions().size() == versionCountBeforeStaleSave,
            QStringLiteral("目标已变化后，过期的改写候选仍被另存为独立版本。"));
    require(!projectController.acceptAiTask(rewriteTaskId)
                && projectController.scriptText() == QStringLiteral("用户后来修改的正式段落。"),
            QStringLiteral("过期的 AI 改写候选覆盖了任务准备后更新的正式段落。"));
    projectController.retrySave();
    QEventLoop saveWait;
    QTimer::singleShot(1200, &saveWait, &QEventLoop::quit);
    saveWait.exec();
    require(projectController.saveStatus() == QStringLiteral("saved"),
            QStringLiteral("改写保护测试的正式内容未能保存。"));
    const QString interruptedTaskId = generationController.prepareTask(
        QStringLiteral("script_generate"), QStringLiteral("episode"), episodeId,
        profileId, false, false, false, QStringLiteral("中断恢复测试。"));
    require(!interruptedTaskId.isEmpty(), generationController.errorMessage());
    require(projectController.setAiTaskRunning(interruptedTaskId),
            projectController.errorMessage());
    require(projectController.closeProject(), projectController.errorMessage());
    require(projectController.openProject(acceptedPath), projectController.errorMessage());
    require(projectController.aiTask(interruptedTaskId)
                .value(QStringLiteral("status")).toString() == QStringLiteral("interrupted")
                && projectController.scriptText()
                       == QStringLiteral("用户后来修改的正式段落。"),
            QStringLiteral("重开时没有把运行中断的任务标记为结果未知，或影响了正式剧本。"));
    const QString retryTaskId = generationController.prepareRetry(interruptedTaskId);
    require(!retryTaskId.isEmpty()
                && retryTaskId != interruptedTaskId
                && projectController.aiTask(retryTaskId)
                       .value(QStringLiteral("status")).toString()
                       == QStringLiteral("awaiting_confirmation"),
            QStringLiteral("中断任务没有保留原记录并创建需重新确认的新尝试。"));
    require(generationController.cancelTask(retryTaskId), generationController.errorMessage());
    const QVariantMap projectContext = projectController.aiContextSnapshot(
        QStringLiteral("project"), projectController.currentProjectId(), false, false, false);
    const QVariantMap storyTaskValues{
        {QStringLiteral("operation"), QStringLiteral("story_development")},
        {QStringLiteral("targetType"), QStringLiteral("project")},
        {QStringLiteral("targetId"), projectController.currentProjectId()},
        {QStringLiteral("targetTitle"), projectController.currentProjectName()},
        {QStringLiteral("serviceId"), profileId},
        {QStringLiteral("serviceName"), profile.name},
        {QStringLiteral("endpoint"), profile.endpoint},
        {QStringLiteral("model"), profile.model},
        {QStringLiteral("contextManifestJson"), projectContext.value(
             QStringLiteral("contextManifestJson"))},
        {QStringLiteral("systemInstruction"), QStringLiteral("只返回指定字段的 JSON。")},
        {QStringLiteral("requestText"), QStringLiteral("整理全剧故事发展字段。")}
    };
    const QString storyTaskId = projectController.prepareAiTask(storyTaskValues);
    require(!storyTaskId.isEmpty(), projectController.errorMessage());
    require(projectController.setAiTaskRunning(storyTaskId), projectController.errorMessage());
    require(projectController.completeAiTask(
                storyTaskId,
                QStringLiteral("{\"theme\":\"创作需要勇气。\",\"centralConflict\":\"主角必须在午夜前找到失踪的剧本。\"}"),
                {}), projectController.errorMessage());
    require(projectController.currentProjectStory()
                .value(QStringLiteral("centralConflict")).toString().isEmpty()
                && projectController.currentProjectStory()
                       .value(QStringLiteral("theme")).toString().isEmpty(),
            QStringLiteral("故事发展候选在用户确认前改写了正式创作简报。"));
    const QString selectedStoryFields = QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("values"), QJsonObject{
             {QStringLiteral("theme"), QStringLiteral("创作需要勇气。")},
             {QStringLiteral("centralConflict"),
              QStringLiteral("主角必须在午夜前找到失踪的剧本。")}}},
        {QStringLiteral("selected"), QJsonArray{QStringLiteral("theme")}}
    }).toJson(QJsonDocument::Compact));
    require(projectController.updateAiTaskCandidate(storyTaskId, selectedStoryFields),
            projectController.errorMessage());
    require(projectController.acceptAiTask(storyTaskId), projectController.errorMessage());
    require(projectController.currentProjectStory()
                .value(QStringLiteral("centralConflict")).toString().isEmpty()
                && projectController.currentProjectStory()
                       .value(QStringLiteral("theme")).toString()
                       == QStringLiteral("创作需要勇气。"),
            QStringLiteral("确认故事字段候选时没有只写入用户勾选的字段。"));
    const QString projectId = projectController.currentProjectId();
    const QString bibleTaskId = generationController.prepareTask(
        QStringLiteral("bible_suggest"), QStringLiteral("project"), projectId,
        profileId, true, true, false, QStringLiteral("建议关键人物和地点。"));
    require(!bibleTaskId.isEmpty(), projectController.errorMessage());
    require(projectController.aiTask(bibleTaskId)
                .value(QStringLiteral("systemInstruction")).toString()
                .contains(QStringLiteral("certaintyStatus"))
                && projectController.aiTask(bibleTaskId)
                       .value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("建议关键人物和地点。")),
            QStringLiteral("创作圣经建议没有构建用户可查看的结构化候选请求。"));
    require(projectController.setAiTaskRunning(bibleTaskId), projectController.errorMessage());
    const QJsonArray bibleItems{
        QJsonObject{
            {QStringLiteral("selected"), true},
            {QStringLiteral("type"), QStringLiteral("character")},
            {QStringLiteral("name"), QStringLiteral("林岚")},
            {QStringLiteral("description"), QStringLiteral("试图找回被删掉的故事。")},
            {QStringLiteral("certaintyStatus"), QStringLiteral("provisional")},
            {QStringLiteral("details"), QJsonObject{
                 {QStringLiteral("goal"), QStringLiteral("找回故事原稿。")},
                 {QStringLiteral("costume"), QStringLiteral("深蓝色长风衣")},
                 {QStringLiteral("hairstyle"), QStringLiteral("齐肩微卷发")},
                 {QStringLiteral("ageAppearance"), QStringLiteral("约三十岁")},
                 {QStringLiteral("bodyType"), QStringLiteral("高挑偏瘦")},
                 {QStringLiteral("signatureFeatures"), QStringLiteral("右眉尾有一道浅疤")}}}
        },
        QJsonObject{
            {QStringLiteral("selected"), false},
            {QStringLiteral("type"), QStringLiteral("location")},
            {QStringLiteral("name"), QStringLiteral("深夜编辑室")},
            {QStringLiteral("description"), QStringLiteral("主要工作地点。")},
            {QStringLiteral("certaintyStatus"), QStringLiteral("undecided")},
            {QStringLiteral("details"), QJsonObject{
                 {QStringLiteral("function"), QStringLiteral("故事发生地点。")}}}
        }
    };
    const QString bibleCandidateJson = QString::fromUtf8(QJsonDocument(
        QJsonObject{{QStringLiteral("items"), bibleItems}}).toJson(QJsonDocument::Compact));
    const qsizetype bibleCountBefore = projectController.bibleItems().size();
    require(projectController.completeAiTask(bibleTaskId, bibleCandidateJson, {}),
            projectController.errorMessage());
    require(projectController.bibleItems().size() == bibleCountBefore,
            QStringLiteral("创作圣经候选在人工确认前写入了正式设定。"));
    require(!projectController.acceptAiTask(bibleTaskId)
                && projectController.bibleItems().size() == bibleCountBefore,
            QStringLiteral("创作圣经候选绕过逐项选择直接写入。"));
    QJsonArray noSelectionItems = bibleItems;
    for (qsizetype index = 0; index < noSelectionItems.size(); ++index) {
        QJsonObject item = noSelectionItems[index].toObject();
        item.insert(QStringLiteral("selected"), false);
        noSelectionItems.replace(index, item);
    }
    const QString noSelectionJson = QString::fromUtf8(QJsonDocument(
        QJsonObject{{QStringLiteral("items"), noSelectionItems}})
                                                   .toJson(QJsonDocument::Compact));
    require(!projectController.acceptAiBibleCandidates(bibleTaskId, noSelectionJson)
                && projectController.bibleItems().size() == bibleCountBefore,
            QStringLiteral("没有勾选候选时仍修改了正式创作圣经。"));
    require(projectController.acceptAiBibleCandidates(bibleTaskId, bibleCandidateJson),
            projectController.errorMessage());
    const QVariantList acceptedBibleItems = projectController.bibleItems();
    require(acceptedBibleItems.size() == bibleCountBefore + 1
                && acceptedBibleItems.last().toMap().value(QStringLiteral("name")).toString()
                       == QStringLiteral("林岚")
                && acceptedBibleItems.last().toMap().value(QStringLiteral("certaintyStatus")).toString()
                       == QStringLiteral("provisional")
                && acceptedBibleItems.last().toMap().value(QStringLiteral("details")).toMap()
                       .value(QStringLiteral("goal")).toString()
                       == QStringLiteral("找回故事原稿。")
                && acceptedBibleItems.last().toMap().value(QStringLiteral("details")).toMap()
                       .value(QStringLiteral("costume")).toString()
                       == QStringLiteral("深蓝色长风衣")
                && acceptedBibleItems.last().toMap().value(QStringLiteral("details")).toMap()
                       .value(QStringLiteral("hairstyle")).toString()
                       == QStringLiteral("齐肩微卷发")
                && acceptedBibleItems.last().toMap().value(QStringLiteral("details")).toMap()
                       .value(QStringLiteral("ageAppearance")).toString()
                       == QStringLiteral("约三十岁")
                && acceptedBibleItems.last().toMap().value(QStringLiteral("details")).toMap()
                       .value(QStringLiteral("bodyType")).toString()
                       == QStringLiteral("高挑偏瘦")
                && acceptedBibleItems.last().toMap().value(QStringLiteral("details")).toMap()
                       .value(QStringLiteral("signatureFeatures")).toString()
                       == QStringLiteral("右眉尾有一道浅疤")
                && projectController.aiTask(bibleTaskId).value(QStringLiteral("status")).toString()
                       == QStringLiteral("accepted"),
            QStringLiteral("逐项确认没有只采纳选定设定，或丢失暂定状态和详情。"));
    const QString bibleSavedPath = projectController.currentProjectPath();
    require(projectController.closeProject(), projectController.errorMessage());
    require(projectController.openProject(bibleSavedPath), projectController.errorMessage());
    require(projectController.bibleItems().size() == bibleCountBefore + 1
                && projectController.aiTask(bibleTaskId).value(QStringLiteral("status")).toString()
                       == QStringLiteral("accepted"),
            QStringLiteral("已采纳的创作圣经候选重开后未恢复。"));

    QVariantMap targetBibleItem = projectController.bibleItems().last().toMap();
    const QString targetBibleItemId = targetBibleItem.value(QStringLiteral("id")).toString();
    require(projectController.setBibleItemCertaintyStatus(targetBibleItemId,
                                                          QStringLiteral("confirmed")),
            projectController.errorMessage());
    require(projectController.addBibleItemReference(
                targetBibleItemId, QStringLiteral("人物原型笔记"), QStringLiteral("来源")),
            projectController.errorMessage());
    require(projectController.setEpisodeBibleReference(targetBibleItemId, true),
            projectController.errorMessage());
    targetBibleItem = projectController.bibleItems().last().toMap();
    const QString originalBibleName = targetBibleItem.value(QStringLiteral("name")).toString();
    const QString originalBibleDescription =
        targetBibleItem.value(QStringLiteral("description")).toString();
    const QString originalBibleGoal = targetBibleItem.value(QStringLiteral("details")).toMap()
                                          .value(QStringLiteral("goal")).toString();
    const QVariantList originalBibleReferences =
        targetBibleItem.value(QStringLiteral("references")).toList();

    const QVariantMap bibleUpdateContext = projectController.aiContextSnapshot(
        QStringLiteral("bible_item"), targetBibleItemId, false, true, false);
    require(bibleUpdateContext.value(QStringLiteral("valid")).toBool(),
            bibleUpdateContext.value(QStringLiteral("error")).toString());
    const QJsonObject bibleUpdateManifest = QJsonDocument::fromJson(
        bibleUpdateContext.value(QStringLiteral("contextManifestJson")).toString().toUtf8())
                                                .object();
    require(bibleUpdateManifest.value(QStringLiteral("sources")).toArray().size() == 1
                && bibleUpdateManifest.value(QStringLiteral("targetBibleItemSnapshot"))
                       .toObject().value(QStringLiteral("id")).toString()
                       == targetBibleItemId,
            QStringLiteral("修改创作圣经的上下文未限制为所选条目或未保存原始快照。"));
    require(bibleUpdateManifest.value(QStringLiteral("targetBibleItemSha256")).toString()
                == bibleFingerprintFromMap(targetBibleItem),
            QStringLiteral("创作圣经任务快照与当前条目指纹不一致。"));

    const QString rejectedUpdateTaskId = generationController.prepareTask(
        QStringLiteral("bible_update_suggest"), QStringLiteral("bible_item"),
        targetBibleItemId, profileId, false, true, false,
        QStringLiteral("建议调整角色动机。"), 1,
        QStringLiteral("用户补充：她曾经在寻找姐姐时被误导。"));
    require(!rejectedUpdateTaskId.isEmpty(), generationController.errorMessage());
    const QVariantMap rejectedUpdateTask = projectController.aiTask(rejectedUpdateTaskId);
    require(rejectedUpdateTask.value(QStringLiteral("systemInstruction")).toString()
                .contains(QStringLiteral("items"))
                && rejectedUpdateTask.value(QStringLiteral("requestText")).toString()
                       .contains(originalBibleName)
                && rejectedUpdateTask.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("用户补充上下文：\n用户补充：她曾经在寻找姐姐时被误导。"))
                && QJsonDocument::fromJson(rejectedUpdateTask.value(
                       QStringLiteral("contextManifestJson")).toString().toUtf8())
                       .object().value(QStringLiteral("sources")).toArray().last().toObject()
                       .value(QStringLiteral("type")).toString()
                       == QStringLiteral("user_supplied_context"),
            QStringLiteral("既有设定修改操作没有生成结构化请求或目标上下文。"));
    require(projectController.setAiTaskRunning(rejectedUpdateTaskId),
            projectController.errorMessage());
    const QString rawBibleUpdateCandidate = QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("items"), QJsonArray{QJsonObject{
             {QStringLiteral("name"), QStringLiteral("未确认的新名字")},
             {QStringLiteral("description"), QStringLiteral("未确认的新说明")},
             {QStringLiteral("details"), QJsonObject{
                  {QStringLiteral("goal"), QStringLiteral("未确认的新目标")}}}}}}
    }).toJson(QJsonDocument::Compact));
    require(projectController.completeAiTask(rejectedUpdateTaskId,
                                             rawBibleUpdateCandidate, {}),
            projectController.errorMessage());
    const QString noSelectedBibleFields = QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("items"), QJsonArray{QJsonObject{
             {QStringLiteral("targetId"), targetBibleItemId},
             {QStringLiteral("selected"), true},
             {QStringLiteral("name"), QStringLiteral("未确认的新名字")},
             {QStringLiteral("selectedFields"), QJsonArray{}}}}}
    }).toJson(QJsonDocument::Compact));
    require(!projectController.acceptAiBibleUpdateCandidates(rejectedUpdateTaskId,
                                                              noSelectedBibleFields)
                && projectController.bibleItems().last().toMap()
                       .value(QStringLiteral("name")).toString() == originalBibleName,
            QStringLiteral("没有勾选字段时创作圣经条目被修改。"));
    require(!projectController.acceptAiTask(rejectedUpdateTaskId)
                && projectController.bibleItems().last().toMap()
                       .value(QStringLiteral("description")).toString()
                       == originalBibleDescription,
            QStringLiteral("既有设定修改绕过了专用候选确认流程。"));
    require(projectController.rejectAiTask(rejectedUpdateTaskId),
            projectController.errorMessage());
    require(projectController.bibleItems().last().toMap()
                .value(QStringLiteral("details")).toMap()
                .value(QStringLiteral("goal")).toString() == originalBibleGoal,
            QStringLiteral("拒绝修改候选后正式创作圣经发生变化。"));
    const QString acceptedUpdateTaskId = generationController.prepareTask(
        QStringLiteral("bible_update_suggest"), QStringLiteral("bible_item"),
        targetBibleItemId, profileId, false, true, false,
        QStringLiteral("调整角色说明和目标。"));
    require(!acceptedUpdateTaskId.isEmpty(), generationController.errorMessage());
    require(projectController.setAiTaskRunning(acceptedUpdateTaskId),
            projectController.errorMessage());
    require(projectController.completeAiTask(acceptedUpdateTaskId,
                                             rawBibleUpdateCandidate, {}),
            projectController.errorMessage());
    const QString selectedBibleUpdate = QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("items"), QJsonArray{QJsonObject{
             {QStringLiteral("targetId"), targetBibleItemId},
             {QStringLiteral("selected"), true},
             {QStringLiteral("name"), QStringLiteral("用户未选择的新名字")},
             {QStringLiteral("description"), QStringLiteral("用户确认的新说明")},
             {QStringLiteral("details"), QJsonObject{
                  {QStringLiteral("goal"), QStringLiteral("用户确认的新目标")}}},
             {QStringLiteral("selectedFields"), QJsonArray{
                  QStringLiteral("description"), QStringLiteral("details.goal")}}}}}
    }).toJson(QJsonDocument::Compact));
    require(projectController.updateAiTaskCandidate(acceptedUpdateTaskId,
                                                     selectedBibleUpdate),
            projectController.errorMessage());
    const qsizetype bibleHistoryBeforeUpdate =
        projectController.bibleItemHistory(targetBibleItemId).size();
    require(projectController.acceptAiBibleUpdateCandidates(acceptedUpdateTaskId,
                                                             selectedBibleUpdate),
            projectController.errorMessage());
    targetBibleItem = projectController.bibleItems().last().toMap();
    require(targetBibleItem.value(QStringLiteral("id")).toString() == targetBibleItemId
                && targetBibleItem.value(QStringLiteral("name")).toString() == originalBibleName
                && targetBibleItem.value(QStringLiteral("description")).toString()
                       == QStringLiteral("用户确认的新说明")
                && targetBibleItem.value(QStringLiteral("details")).toMap()
                       .value(QStringLiteral("goal")).toString()
                       == QStringLiteral("用户确认的新目标")
                && targetBibleItem.value(QStringLiteral("certaintyStatus")).toString()
                       == QStringLiteral("confirmed")
                && targetBibleItem.value(QStringLiteral("references")).toList()
                       == originalBibleReferences
                && targetBibleItem.value(QStringLiteral("referenced")).toBool()
                && projectController.bibleItemHistory(targetBibleItemId).size()
                       > bibleHistoryBeforeUpdate
                && projectController.aiTask(acceptedUpdateTaskId)
                       .value(QStringLiteral("status")).toString()
                       == QStringLiteral("accepted"),
            QStringLiteral("确认修改未按选择更新字段，或丢失身份、状态、引用与历史。"));

    const QString staleUpdateTaskId = generationController.prepareTask(
        QStringLiteral("bible_update_suggest"), QStringLiteral("bible_item"),
        targetBibleItemId, profileId, false, true, false,
        QStringLiteral("检查设定更新期间变化保护。"));
    require(!staleUpdateTaskId.isEmpty(), generationController.errorMessage());
    require(projectController.setAiTaskRunning(staleUpdateTaskId),
            projectController.errorMessage());
    require(projectController.completeAiTask(staleUpdateTaskId,
                                             rawBibleUpdateCandidate, {}),
            projectController.errorMessage());
    const QString staleBibleDescription = QStringLiteral("生成后用户修改的说明。");
    require(projectController.updateBibleItem(targetBibleItemId, originalBibleName,
                                              staleBibleDescription),
            projectController.errorMessage());
    require(!projectController.acceptAiBibleUpdateCandidates(staleUpdateTaskId,
                                                              selectedBibleUpdate)
                && projectController.bibleItems().last().toMap()
                       .value(QStringLiteral("description")).toString()
                       == staleBibleDescription,
            QStringLiteral("过期创作圣经修改候选覆盖了生成后用户所做的修改。"));

    const QString immutableUpdateTaskId = generationController.prepareTask(
        QStringLiteral("bible_update_suggest"), QStringLiteral("bible_item"),
        targetBibleItemId, profileId, false, true, false,
        QStringLiteral("验证禁止改变状态保护。"));
    require(!immutableUpdateTaskId.isEmpty(), generationController.errorMessage());
    require(projectController.setAiTaskRunning(immutableUpdateTaskId),
            projectController.errorMessage());
    require(projectController.completeAiTask(immutableUpdateTaskId,
                                             rawBibleUpdateCandidate, {}),
            projectController.errorMessage());
    require(projectController.setBibleItemCertaintyStatus(targetBibleItemId,
                                                          QStringLiteral("immutable")),
            projectController.errorMessage());
    require(!projectController.acceptAiBibleUpdateCandidates(immutableUpdateTaskId,
                                                              selectedBibleUpdate)
                && projectController.bibleItems().last().toMap()
                       .value(QStringLiteral("description")).toString()
                       == staleBibleDescription,
            QStringLiteral("禁止改变的设定仍能被 AI 修改候选覆盖。"));
    const QString acceptedUpdateCandidatePath = projectController.currentProjectPath();
    projectController.retrySave();
    QEventLoop bibleSaveWait;
    QObject::connect(&projectController,
                     &sceneforge::project::ProjectController::saveStatusChanged,
                     &bibleSaveWait, [&] {
        if (projectController.saveStatus() == QStringLiteral("saved")) {
            bibleSaveWait.quit();
        }
    });
    if (projectController.saveStatus() != QStringLiteral("saved")) {
        QTimer::singleShot(3000, &bibleSaveWait, &QEventLoop::quit);
        bibleSaveWait.exec();
    }
    require(projectController.saveStatus() == QStringLiteral("saved"),
            QStringLiteral("保存创作圣经修改保护测试数据失败：")
                + projectController.errorMessage());
    require(projectController.closeProject(), projectController.errorMessage());
    require(projectController.openProject(acceptedUpdateCandidatePath),
            projectController.errorMessage());
    const QVariantMap restoredUpdateTask = projectController.aiTask(acceptedUpdateTaskId);
    const QJsonObject restoredUpdateCandidate = QJsonDocument::fromJson(
        restoredUpdateTask.value(QStringLiteral("candidateText")).toString().toUtf8())
                                                  .object();
    require(restoredUpdateTask.value(QStringLiteral("status")).toString()
                == QStringLiteral("accepted")
                && restoredUpdateCandidate.value(QStringLiteral("items")).toArray().first()
                       .toObject().value(QStringLiteral("selectedFields")).toArray().size() == 2
                && projectController.bibleItems().last().toMap()
                       .value(QStringLiteral("description")).toString()
                       == staleBibleDescription
                && projectController.bibleItems().last().toMap()
                       .value(QStringLiteral("certaintyStatus")).toString()
                       == QStringLiteral("immutable"),
            QStringLiteral("重开后已采纳候选、字段选择或创作圣经状态未恢复。"));
    require(projectController.closeProject(), projectController.errorMessage());
}

void verifyBibleUpdateMultipleCandidateFlow()
{
    const auto candidateContent = [](const QString& description, const QString& goal) {
        return QString::fromUtf8(QJsonDocument(QJsonObject{
            {QStringLiteral("items"), QJsonArray{QJsonObject{
                {QStringLiteral("description"), description},
                {QStringLiteral("details"), QJsonObject{
                    {QStringLiteral("goal"), goal}}}}}}
        }).toJson(QJsonDocument::Compact));
    };
    QJsonArray choices;
    for (const auto& [description, goal] : {
             std::pair{QStringLiteral("第一方案说明"), QStringLiteral("第一方案目标。")},
             std::pair{QStringLiteral("第二方案说明"), QStringLiteral("第二方案目标。")},
             std::pair{QStringLiteral("第三方案说明"), QStringLiteral("第三方案目标。")}}) {
        choices.append(QJsonObject{{QStringLiteral("message"), QJsonObject{
            {QStringLiteral("role"), QStringLiteral("assistant")},
            {QStringLiteral("content"), candidateContent(description, goal)}}}});
    }
    MockHttpServer server(200, QJsonDocument(QJsonObject{
        {QStringLiteral("choices"), choices}
    }).toJson(QJsonDocument::Compact));
    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), QStringLiteral("无法创建多候选测试目录。"));

    MemoryCredentialStore credentialStore;
    sceneforge::ai::AiSettingsController settingsController(&credentialStore);
    const sceneforge::ai::AiServiceProfile profile = profileFor(server);
    const QString profileId = settingsController.upsertProfile(profile.toVariantMap(false));
    require(!profileId.isEmpty(), QStringLiteral("多候选服务配置失败：")
                                      + settingsController.errorMessage());
    require(settingsController.saveCredential(profileId, QStringLiteral("test-only-secret")),
            QStringLiteral("多候选凭据保存失败：") + settingsController.errorMessage());

    sceneforge::project::ProjectController projectController;
    require(projectController.setLibraryRoot(
                QDir(temporaryDirectory.path()).filePath(QStringLiteral("作品库"))),
            QStringLiteral("设置多候选测试作品库失败：") + projectController.errorMessage());
    require(projectController.createProject(QStringLiteral("创作圣经多候选测试"), QString()),
            QStringLiteral("创建多候选测试作品失败：") + projectController.errorMessage());
    require(projectController.createBibleItem(QStringLiteral("character"),
                                              QStringLiteral("沈遥"),
                                              QStringLiteral("寻找失踪的姐姐。")),
            QStringLiteral("创建待修改设定失败：") + projectController.errorMessage());
    const QVariantMap original = projectController.bibleItems().first().toMap();
    const QString itemId = original.value(QStringLiteral("id")).toString();
    require(projectController.updateBibleItemDetail(itemId, QStringLiteral("goal"),
                                                    QStringLiteral("找到姐姐。")),
            QStringLiteral("设置原始角色目标失败：") + projectController.errorMessage());

    sceneforge::ai::AiGenerationController generationController(
        &projectController, &settingsController, &credentialStore);
    const QString taskId = generationController.prepareTask(
        QStringLiteral("bible_update_suggest"), QStringLiteral("bible_item"), itemId,
        profileId, false, true, false, QStringLiteral("给出不同的角色动机方案。"), 3);
    require(!taskId.isEmpty(), generationController.errorMessage());
    const QVariantMap preparedTask = projectController.aiTask(taskId);
    require(preparedTask.value(QStringLiteral("contextManifestJson")).toString()
                .contains(QStringLiteral("\"candidateCount\":3"))
                && preparedTask.value(QStringLiteral("systemInstruction")).toString()
                       .contains(QStringLiteral("独立方案"))
                && server.request().isEmpty(),
            QStringLiteral("既有设定多候选请求预览未记录方案数，或预览时提前发送。"));

    bool taskFinished = false;
    QEventLoop wait;
    QObject::connect(&projectController,
                     &sceneforge::project::ProjectController::aiGenerationTasksChanged,
                     &wait, [&] {
        if (projectController.aiTask(taskId).value(QStringLiteral("status")).toString()
            == QStringLiteral("succeeded")) {
            taskFinished = true;
            wait.quit();
        }
    });
    require(generationController.submitPreparedTask(taskId), generationController.errorMessage());
    if (!taskFinished) {
        QTimer::singleShot(5000, &wait, &QEventLoop::quit);
        wait.exec();
    }
    const QByteArray request = server.request();
    const qsizetype bodyStart = request.indexOf("\r\n\r\n") + 4;
    const QJsonObject requestBody = QJsonDocument::fromJson(request.mid(bodyStart)).object();
    const QJsonObject result = QJsonDocument::fromJson(
        projectController.aiTask(taskId).value(QStringLiteral("candidateText")).toString()
            .toUtf8()).object();
    const QJsonArray returnedCandidates = result.value(QStringLiteral("candidates")).toArray();
    require(taskFinished && requestBody.value(QStringLiteral("n")).toInt() == 3
                && result.value(QStringLiteral("format")).toString()
                       == QStringLiteral("sceneforge.bible-update-candidates.v1")
                && returnedCandidates.size() == 3
                && returnedCandidates.at(1).toString().contains(QStringLiteral("第二方案说明"))
                && projectController.bibleItems().first().toMap()
                       .value(QStringLiteral("description")).toString()
                       == QStringLiteral("寻找失踪的姐姐。"),
            QStringLiteral("既有设定多候选未被封装保存，或服务返回候选时修改了正式设定。"));

    const QString selectedCandidate = QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("items"), QJsonArray{QJsonObject{
            {QStringLiteral("targetId"), itemId},
            {QStringLiteral("selected"), true},
            {QStringLiteral("description"), QStringLiteral("第二方案说明")},
            {QStringLiteral("details"), QJsonObject{
                {QStringLiteral("goal"), QStringLiteral("第二方案目标。")}}},
            {QStringLiteral("selectedFields"), QJsonArray{
                QStringLiteral("description"), QStringLiteral("details.goal")}}}}}
    }).toJson(QJsonDocument::Compact));
    require(projectController.updateAiTaskCandidate(taskId, selectedCandidate),
            projectController.errorMessage());
    require(projectController.acceptAiBibleUpdateCandidates(taskId, selectedCandidate),
            projectController.errorMessage());
    const QVariantMap accepted = projectController.bibleItems().first().toMap();
    require(accepted.value(QStringLiteral("id")).toString() == itemId
                && accepted.value(QStringLiteral("name")).toString()
                       == original.value(QStringLiteral("name")).toString()
                && accepted.value(QStringLiteral("description")).toString()
                       == QStringLiteral("第二方案说明")
                && accepted.value(QStringLiteral("details")).toMap()
                       .value(QStringLiteral("goal")).toString()
                       == QStringLiteral("第二方案目标。"),
            QStringLiteral("确认第二个方案后没有只更新该方案选中的字段。"));

    const QString projectPath = projectController.currentProjectPath();
    projectController.retrySave();
    if (projectController.saveStatus() != QStringLiteral("saved")) {
        QEventLoop saveWait;
        QObject::connect(&projectController,
                         &sceneforge::project::ProjectController::saveStatusChanged,
                         &saveWait, [&] {
            if (projectController.saveStatus() == QStringLiteral("saved")) {
                saveWait.quit();
            }
        });
        QTimer::singleShot(3000, &saveWait, &QEventLoop::quit);
        saveWait.exec();
    }
    require(projectController.saveStatus() == QStringLiteral("saved"),
            QStringLiteral("保存多候选采纳结果失败：") + projectController.errorMessage());
    require(projectController.closeProject(), projectController.errorMessage());
    require(projectController.openProject(projectPath), projectController.errorMessage());
    const QVariantMap restoredTask = projectController.aiTask(taskId);
    require(restoredTask.value(QStringLiteral("status")).toString()
                == QStringLiteral("accepted")
                && restoredTask.value(QStringLiteral("candidateText")).toString()
                       == selectedCandidate
                && projectController.bibleItems().first().toMap()
                       .value(QStringLiteral("description")).toString()
                       == QStringLiteral("第二方案说明"),
            QStringLiteral("重开作品后没有恢复选定的设定候选。"));
    require(projectController.closeProject(), projectController.errorMessage());
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("AiTextAdapterTests"));
    QTemporaryDir settingsDirectory;
    try {
        require(settingsDirectory.isValid(), QStringLiteral("无法创建 AI 文本测试配置目录。"));
        // 每轮使用独立设置，避免服务配置累积后污染结果并拖慢所有服务查找。
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.filePath("user"));
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settingsDirectory.filePath("system"));
        verifyStructuredResponseAndRequestScope();
        verifyMultipleCandidateResponse();
        verifyAuthenticationFailure();
        verifyResponseSizeLimit();
        verifyGenerationResponseSafety();
        verifyPendingRequestsProtectProject();
        verifyCancellation();
        verifyGenerationFailureAndRunningCancellation();
        verifyStructuredScriptAnalysisPreview();
        verifyScriptOperationTargetMatrix();
        verifyScriptBlockGenerationReplacesSelectedTarget();
        verifyScriptServiceResponseTargetMatrix();
        verifyProjectScriptGenerationFlow();
        verifyScopedScriptContinuationPlacementAndStaleness();
        verifyBatchScriptRewriteGenerationFlow();
        verifySingleCandidateSceneReviewEnvelope();
        verifyGenerationConfirmationAndCandidateFlow();
        verifyBibleUpdateMultipleCandidateFlow();
        std::cout << "PASS: OpenAI-compatible text requests, structured responses, errors, and cancellation\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}

#include "aitextadapter_tests.moc"
