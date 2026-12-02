#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QTimer>
#include <QDir>
#include <QFileInfo>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// 只操作本测试进程创建、标题匹配的 Windows 文件窗口，不发送全局按键。
class NativeFileDialogDriver final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString result READ result NOTIFY changed)
public:
    explicit NativeFileDialogDriver(QObject* parent = nullptr) : QObject(parent)
    {
        m_timer.setInterval(100);
        connect(&m_timer, &QTimer::timeout, this, &NativeFileDialogDriver::tick);
    }
    QString result() const { return m_result; }
    Q_INVOKABLE void arm(const QString& title, const QString& path, bool cancel)
    {
        m_title = title; m_path = path; m_cancel = cancel;
        m_result = QStringLiteral("waiting"); m_elapsed.start(); m_timer.start(); emit changed();
    }
signals:
    void changed();
private:
    void tick()
    {
#ifdef Q_OS_WIN
        struct Search { DWORD pid; QString title; HWND window = nullptr; } search{GetCurrentProcessId(), m_title};
        EnumWindows([](HWND window, LPARAM context) -> BOOL {
            auto& search = *reinterpret_cast<Search*>(context);
            DWORD pid = 0; GetWindowThreadProcessId(window, &pid);
            wchar_t name[256]{}; wchar_t kind[128]{};
            GetWindowTextW(window, name, 256); GetClassNameW(window, kind, 128);
            if (pid == search.pid && IsWindowVisible(window) && QString::fromWCharArray(kind) == "#32770"
                && QString::fromWCharArray(name) == search.title) { search.window = window; return FALSE; }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        if (search.window) {
            if (m_cancel) {
                PostMessageW(search.window, WM_COMMAND, IDCANCEL, 0);
                m_result = QStringLiteral("native-cancelled");
            } else if (m_path.isEmpty()) {
                // 目录测试由 currentFolder 指定浏览位置，再通过真实窗口确认当前目录。
                PostMessageW(search.window, WM_COMMAND, IDOK, 0);
                m_result = QStringLiteral("native-accepted");
            } else {
                HWND edit = nullptr;
                EnumChildWindows(search.window, [](HWND window, LPARAM context) -> BOOL {
                    wchar_t kind[128]{}; GetClassNameW(window, kind, 128);
                    if (QString::fromWCharArray(kind) == "Edit" && GetDlgCtrlID(window) == 1148) {
                        *reinterpret_cast<HWND*>(context) = window; return FALSE;
                    }
                    return TRUE;
                }, reinterpret_cast<LPARAM>(&edit));
                if (!edit) {
                    // 新版保存窗口的文件名框使用 1001；仅在唯一可见编辑框匹配时操作。
                    struct Edits { HWND file = nullptr; int count = 0; } edits;
                    EnumChildWindows(search.window, [](HWND window, LPARAM context) -> BOOL {
                        wchar_t kind[128]{}; GetClassNameW(window, kind, 128);
                        if (QString::fromWCharArray(kind) == "Edit" && IsWindowVisible(window) && IsWindowEnabled(window)) {
                            auto& edits = *reinterpret_cast<Edits*>(context);
                            ++edits.count;
                            if (GetDlgCtrlID(window) == 1001) edits.file = window;
                        }
                        return TRUE;
                    }, reinterpret_cast<LPARAM>(&edits));
                    if (edits.count == 1) edit = edits.file;
                }
                if (!edit) {
                    if (m_elapsed.elapsed() < 10000) return;
                    QString controls;
                    EnumChildWindows(search.window, [](HWND window, LPARAM context) -> BOOL {
                        wchar_t kind[128]{}; GetClassNameW(window, kind, 128);
                        if (QString::fromWCharArray(kind) == "Edit")
                            *reinterpret_cast<QString*>(context) += QStringLiteral(" Edit=%1,parent=%2").arg(GetDlgCtrlID(window)).arg(GetDlgCtrlID(GetParent(window)));
                        return TRUE;
                    }, reinterpret_cast<LPARAM>(&controls));
                    PostMessageW(search.window, WM_COMMAND, IDCANCEL, 0);
                    m_result = QStringLiteral("native-filename-control-not-found") + controls;
                } else {
                    const auto path = QDir::toNativeSeparators(m_path).toStdWString();
                    SendMessageW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(path.c_str()));
                    PostMessageW(search.window, WM_COMMAND, IDOK, 0);
                    m_result = QStringLiteral("native-accepted");
                }
            }
            m_timer.stop(); emit changed(); return;
        }
#endif
        if (m_elapsed.elapsed() >= 15000) {
            m_timer.stop(); m_result = QStringLiteral("native-dialog-not-found"); emit changed();
        }
    }
    QTimer m_timer;
    QElapsedTimer m_elapsed;
    QString m_title, m_path, m_result;
    bool m_cancel = false;
};
