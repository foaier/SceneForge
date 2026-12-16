#include "contentcredentials.h"
#include "../project/projectcontroller.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QTemporaryDir>

namespace sceneforge::media {
namespace {
QByteArray fileHash(const QString& path, const std::atomic_bool& cancelled, const QElapsedTimer& clock)
{
    QFile file(path); if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        if (cancelled.load() || clock.elapsed() > 60000) return {};
        const auto bytes = file.read(1024 * 1024); if (bytes.isEmpty()) return {};
        hash.addData(bytes);
    }
    return file.error() == QFileDevice::NoError ? hash.result().toHex() : QByteArray{};
}
}
QVariantMap inspectContentCredential(const QString& path, const QString& expectedSha256, const QString& tool, const std::atomic_bool& cancelled)
{
    const auto fail = [](const QString& state, const QString& message) { return QVariantMap{{"state", state}, {"message", message}}; };
    QElapsedTimer clock; clock.start();
    if (!QFileInfo(tool).isFile()) return fail("unavailable", QStringLiteral("未安装固定版本的凭证读取工具；尚未检查，不能认定没有凭证。"));
    if (fileHash(tool, cancelled, clock) != "83977351b9fb8c2ff662efca60e316bf7e69ffd547a721103c0c252cd69a6b51")
        return fail("unavailable", QStringLiteral("凭证读取工具摘要不符或读取取消；未执行。"));
    const auto sha = fileHash(path, cancelled, clock);
    if (sha.isEmpty() || (!expectedSha256.isEmpty() && sha != expectedSha256.toLatin1()))
        return fail("changed", QStringLiteral("素材已变化、无法读取或检查已取消，请重新核对文件。"));
    QTemporaryDir settingsDirectory;
    if (!settingsDirectory.isValid()) return fail("error", QStringLiteral("无法建立本机凭证检查目录。"));
    QFile settings(settingsDirectory.filePath("offline.json"));
    // 空主机白名单禁止所有 SDK 网络请求；不加载用户环境配置、远程凭证或在线 OCSP。
    const QByteArray settingsBytes = R"({"core":{"allowed_network_hosts":[],"allow_redirects":false,"decode_identity_assertions":false},"verify":{"remote_manifest_fetch":false,"ocsp_fetch":false,"ocsp_fetch_should_override":false,"verify_after_reading":true}})";
    if (!settings.open(QIODevice::WriteOnly) || settings.write(settingsBytes) != settingsBytes.size() || !settings.flush())
        return fail("error", QStringLiteral("无法写入仅本机读取设置。"));
    settings.close();
    QProcess process; auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto& name : environment.keys()) if (name.startsWith("C2PA", Qt::CaseInsensitive)) environment.remove(name);
    process.setProcessEnvironment(environment); process.setWorkingDirectory(settingsDirectory.path());
    process.setProgram(tool); process.setArguments({QFileInfo(path).absoluteFilePath(), "--settings", settings.fileName()});
    process.start();
    if (!process.waitForStarted(5000)) return fail("unavailable", QStringLiteral("凭证工具无法启动。"));
    QByteArray output, errors; bool stopped = false;
    while (process.state() != QProcess::NotRunning) {
        process.waitForFinished(50); output += process.readAllStandardOutput(); errors += process.readAllStandardError();
        if (cancelled.load() || clock.elapsed() > 60000 || output.size() > 512 * 1024 || errors.size() > 65536) {
            process.kill(); process.waitForFinished(5000); stopped = true; break;
        }
    }
    if (stopped) return fail(cancelled.load() ? "cancelled" : "error", QStringLiteral("凭证检查已取消或超过时间/输出上限；没有形成通过结论。"));
    output += process.readAllStandardOutput(); errors += process.readAllStandardError();
    if (output.size() > 512 * 1024 || errors.size() > 65536) return fail("error", QStringLiteral("凭证报告超过 512 KiB 大小上限，尚未完成检查。"));
    if (fileHash(path, cancelled, clock) != sha) return fail("changed", QStringLiteral("检查期间素材发生变化，结果无效。"));
    const auto document = QJsonDocument::fromJson(output);
    if (process.exitStatus() != QProcess::NormalExit || !document.isObject())
        return fail("unreadable", QStringLiteral("无法读取凭证；文件可能不受支持、没有嵌入凭证或凭证损坏。远程声明没有获取；不能据此断言凭证不存在。"));
    const auto report = document.object();
    const auto active = report.value("active_manifest").toString();
    const auto manifests = report.value("manifests").toObject();
    if (active.isEmpty() || !manifests.contains(active)) return fail("not_detected", QStringLiteral("在支持的本地读取范围内未识别到嵌入凭证；远程声明未获取。"));
    const auto results = report.value("validation_results").toObject().value("activeManifest").toObject();
    QStringList successes, failures;
    for (const auto& value : results.value("success").toArray()) successes.append(value.toObject().value("code").toString());
    for (const auto& value : results.value("failure").toArray()) failures.append(value.toObject().value("code").toString());
    const bool signature = successes.contains("claimSignature.validated");
    const bool binding = successes.contains("assertion.dataHash.match") || successes.contains("assertion.bmffHash.match") || successes.contains("assertion.boxesHash.match");
    // SDK 的 Valid 不等于证书受信，也不等于图像事实为真；分别展示三类状态。
    return {{"state", "recognized"}, {"sourceSha256", QString::fromLatin1(sha)},
        {"checkedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}, {"tool", "c2patool 0.29.1 / c2pa-rs 0.92.0"},
        {"signatureStatus", signature ? "validated" : "not_validated"}, {"contentBindingStatus", binding ? "matched" : "not_validated"},
        {"certificateTrust", successes.contains("signingCredential.trusted") && !failures.contains("signingCredential.untrusted") ? "trusted_by_tool" : "not_established"},
        {"validationState", report.value("validation_state").toString()}, {"failures", failures},
        {"claims", manifests.toVariantMap()}, {"validationResults", report.value("validation_results").toVariant()},
        {"message", QStringLiteral("已识别嵌入凭证。声明来自文件中的签名者；签名/文件绑定、证书信任及内容真实性分开判断。仅本机检查，未获取远程凭证或当前撤销状态，不证明画面事实、作者身份或商业授权。重新编码成片不能保留源素材的签名凭证。")}};
}

ContentCredentialController::ContentCredentialController(project::ProjectController* projects, QObject* parent)
    : QObject(parent), m_projects(projects) {}
ContentCredentialController::~ContentCredentialController()
{
    cancel(); if (m_thread) { m_thread->wait(); delete m_thread; }
}
void ContentCredentialController::cancel() { if (m_cancelled) m_cancelled->store(true); }
bool ContentCredentialController::inspect(const QString& key)
{
    if (busy()) return false;
    const auto baseline = m_projects->trustAssetSnapshot(key);
    const auto asset = baseline.value("asset").toMap(); const auto observed = asset.value("observed").toMap();
    const auto relative = observed.value("path").toString();
    const auto root = QFileInfo(m_projects->currentProjectPath()).canonicalFilePath();
    const auto path = QFileInfo(QDir(root).filePath(relative)).canonicalFilePath();
    if (!baseline.value("ready").toBool() || relative.isEmpty() || root.isEmpty() || !path.startsWith(root + '/', Qt::CaseInsensitive)) {
        m_result = {{"state", "unavailable"}, {"message", QStringLiteral("请选择作品内仍可读取的本地素材文件。")}}; emit changed(); return false;
    }
    const auto tool = QDir(QCoreApplication::applicationDirPath()).filePath("content-credentials/c2patool.exe");
    m_cancelled = std::make_shared<std::atomic_bool>(false);
    auto outcome = std::make_shared<QVariantMap>(); const auto cancelled = m_cancelled;
    m_result = {{"state", "running"}, {"key", key}, {"message", QStringLiteral("正在本机读取和验证来源凭证，不访问网络。")}};
    m_thread = QThread::create([path, observed, tool, outcome, cancelled] { *outcome = inspectContentCredential(path, observed.value("sha256").toString(), tool, *cancelled); });
    connect(m_thread, &QThread::finished, this, [this, baseline, outcome] {
        auto* thread = m_thread; m_thread = nullptr; thread->deleteLater();
        m_result = *outcome; m_result.insert("key", baseline.value("key"));
        m_result.insert("sourceSha256", baseline.value("asset").toMap().value("observed").toMap().value("sha256"));
        m_result.insert("checkedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        if (!m_cancelled->load() && QStringList{"recognized", "not_detected", "unreadable"}.contains(m_result.value("state").toString())
            && !m_projects->saveTrustCredential(baseline, m_result)) {
            m_result.insert("state", "stale"); m_result.insert("message", m_projects->errorMessage());
        }
        emit changed();
    });
    m_thread->start(); emit changed(); return true;
}
}
