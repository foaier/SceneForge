#pragma once
#include <QString>
#include <memory>

class QProcess;
namespace sceneforge::platform {
// Windows 工作进程在创建时进入父进程持有的 Job，父进程异常退出也会结束子进程。
class MediaWorkerProcessGuard final {
public:
    MediaWorkerProcessGuard();
    ~MediaWorkerProcessGuard();
    bool prepare(QProcess* process, QString* error);
private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // 命名空间 sceneforge::platform
