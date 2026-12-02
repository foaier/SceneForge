#pragma once

#include <QDir>
#include <QObject>
#include <QSemaphore>
#include <QUuid>
#include <atomic>
#include <utility>

// 只供界面测试使用：在系统操作边界等待明确放行，失败时不改测试目录。
class ProjectRemovalTestBackend final : public QObject {
    Q_OBJECT
public:
    explicit ProjectRemovalTestBackend(QString trashRoot) : m_trashRoot(std::move(trashRoot)) {}
    Q_INVOKABLE void reset(bool fail) { m_finish.tryAcquire(m_finish.available()); m_entered = false; m_fail = fail; }
    Q_INVOKABLE bool entered() const { return m_entered.load(); }
    Q_INVOKABLE void finish() { m_finish.release(); }
    bool move(const QString& path, QString* error)
    {
        m_entered = true;
        if (!m_finish.tryAcquire(1, 5000)) { *error = QStringLiteral("测试系统操作等待超时"); return false; }
        if (m_fail) { *error = QStringLiteral("模拟回收站拒绝访问"); return false; }
        return QDir().mkpath(m_trashRoot)
            && QDir().rename(path, QDir(m_trashRoot).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    }
private:
    QString m_trashRoot;
    QSemaphore m_finish;
    std::atomic<bool> m_entered = false;
    std::atomic<bool> m_fail = false;
};
