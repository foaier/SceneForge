#include "mediaprobebudget.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

bool applyMediaProbeBudget(QString* error)
{
    struct Job {
        HANDLE handle = nullptr;
        ~Job() { if (handle) CloseHandle(handle); }
    };
    static Job job;
    if (job.handle) return true;
    const HANDLE candidate = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit = 1;
    limits.ProcessMemoryLimit = 768ULL * 1024 * 1024;
    if (!candidate || !SetInformationJobObject(candidate, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
        || !AssignProcessToJobObject(candidate, GetCurrentProcess())) {
        if (candidate) CloseHandle(candidate);
        if (error) *error = QStringLiteral("无法建立媒体探测的进程资源上限，未开始解码。");
        return false;
    }
    // 不使用 KILL_ON_JOB_CLOSE：正常输出回执后由进程自然退出，异常/超时由父进程结束。
    job.handle = candidate; return true;
}
