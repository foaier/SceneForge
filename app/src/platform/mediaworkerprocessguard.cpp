#include "mediaworkerprocessguard.h"
#include <QProcess>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace sceneforge::platform {
struct MediaWorkerProcessGuard::State {
#ifdef Q_OS_WIN
    HANDLE job = nullptr;
    LPPROC_THREAD_ATTRIBUTE_LIST attributes = nullptr;
    bool initialized = false;
    STARTUPINFOEXW startup{};
    ~State() {
        if (initialized) DeleteProcThreadAttributeList(attributes);
        if (attributes) HeapFree(GetProcessHeap(), 0, attributes);
        if (job) CloseHandle(job);
    }
#endif
};
MediaWorkerProcessGuard::MediaWorkerProcessGuard() = default;
MediaWorkerProcessGuard::~MediaWorkerProcessGuard() = default;
bool MediaWorkerProcessGuard::prepare(QProcess* process, QString* error)
{
    const auto fail = [&] { if (error) *error = QStringLiteral("无法建立媒体工作进程的退出保护，未启动任务。"); return false; };
    if (!process || m_state) return fail();
    auto state = std::make_unique<State>();
#ifdef Q_OS_WIN
    state->job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!state->job || !SetInformationJobObject(state->job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) return fail();
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    if (!bytes) return fail();
    state->attributes = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(GetProcessHeap(), 0, bytes));
    if (!state->attributes || !InitializeProcThreadAttributeList(state->attributes, 1, 0, &bytes)) return fail();
    state->initialized = true;
    if (!UpdateProcThreadAttribute(state->attributes, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
        &state->job, sizeof(state->job), nullptr, nullptr)) return fail();
    // 创建即加入 Job，避免先启动再绑定时留下孤立进程的窗口。
    process->setCreateProcessArgumentsModifier([pointer = state.get()](QProcess::CreateProcessArguments* args) {
        pointer->startup.StartupInfo = *args->startupInfo;
        pointer->startup.StartupInfo.cb = sizeof(STARTUPINFOEXW);
        pointer->startup.lpAttributeList = pointer->attributes;
        args->startupInfo = &pointer->startup.StartupInfo;
        args->flags |= EXTENDED_STARTUPINFO_PRESENT;
    });
#endif
    m_state = std::move(state); return true;
}
} // 命名空间 sceneforge::platform
