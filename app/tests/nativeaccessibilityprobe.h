#pragma once

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantList>

// 独立 Windows UI Automation 客户端只读当前测试进程，不依赖 Qt 内部接口作判断。
class NativeAccessibilityProbe final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList results READ results NOTIFY changed)
public:
    NativeAccessibilityProbe()
    {
        m_timeout.setSingleShot(true);
        m_timeout.setInterval(20000);
        connect(&m_timeout, &QTimer::timeout, this, [this] {
            m_error = QStringLiteral("Windows 辅助技术查询超时。");
            m_process.kill();
        });
        connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            if (m_error.isEmpty()) m_error = m_process.errorString();
            emit changed();
        });
        connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus status) {
                m_timeout.stop();
                if (exitCode != 0 || status != QProcess::NormalExit) {
                    if (m_error.isEmpty()) m_error = QString::fromUtf8(m_process.readAllStandardError());
                    if (m_error.isEmpty()) m_error = QStringLiteral("Windows 辅助技术查询失败。");
                } else {
                    QJsonParseError error;
                    const auto document = QJsonDocument::fromJson(m_process.readAllStandardOutput(), &error);
                    if (!document.isArray()) m_error = error.errorString();
                    else m_results = document.array().toVariantList();
                }
                emit changed();
            });
    }
    ~NativeAccessibilityProbe() override
    {
        if (running()) { m_process.kill(); m_process.waitForFinished(3000); }
    }
    bool running() const { return m_process.state() != QProcess::NotRunning; }
    QString error() const { return m_error; }
    QVariantList results() const { return m_results; }
    Q_INVOKABLE bool start(const QVariantList& names)
    {
        if (running() || !m_files.isValid() || names.isEmpty()) return false;
        m_results.clear(); m_error.clear();
        QFile request(m_files.filePath(QStringLiteral("names.json")));
        const auto bytes = QJsonDocument(QJsonArray::fromVariantList(names)).toJson();
        if (!request.open(QIODevice::WriteOnly | QIODevice::Truncate) || request.write(bytes) != bytes.size()) {
            m_error = QStringLiteral("无法准备辅助技术查询。"); emit changed(); return false;
        }
        request.close();
        // 进程异步运行，Qt 主线程必须继续响应 UI Automation 的读取请求。
        const auto script = QString::fromUtf8(QUICK_TEST_SOURCE_DIR) + QStringLiteral("/../native/read-accessibility.ps1");
        m_process.start(QStringLiteral("powershell.exe"), {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"),
            QStringLiteral("-File"), script, QStringLiteral("-TargetProcessId"), QString::number(QCoreApplication::applicationPid()),
            QStringLiteral("-NamesPath"), request.fileName()});
        m_timeout.start(); emit changed(); return true;
    }
signals:
    void changed();
private:
    QTemporaryDir m_files;
    QProcess m_process;
    QTimer m_timeout;
    QString m_error;
    QVariantList m_results;
};
