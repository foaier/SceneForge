#include "../src/workers/mediaprobebudget.h"
#include <QCoreApplication>
#include <iostream>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QString error;
    if (!applyMediaProbeBudget(&error) || !applyMediaProbeBudget(&error)) { std::cerr << error.toStdString(); return 1; }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    if (!QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &limits, sizeof(limits), nullptr)
        || !(limits.BasicLimitInformation.LimitFlags & JOB_OBJECT_LIMIT_PROCESS_MEMORY)
        || !(limits.BasicLimitInformation.LimitFlags & JOB_OBJECT_LIMIT_ACTIVE_PROCESS)
        || limits.BasicLimitInformation.ActiveProcessLimit != 1 || limits.ProcessMemoryLimit != 768ULL * 1024 * 1024) {
        std::cerr << "Worker job limits not applied\n"; return 1;
    }
    void* tooLarge = VirtualAlloc(nullptr, 1024ULL * 1024 * 1024, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (tooLarge) { VirtualFree(tooLarge, 0, MEM_RELEASE); std::cerr << "Oversized process commitment was allowed\n"; return 1; }
    void* small = VirtualAlloc(nullptr, 16 * 1024 * 1024, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!small) { std::cerr << "Small allocation failed after rejected large allocation\n"; return 1; }
    VirtualFree(small, 0, MEM_RELEASE);
    std::cout << "PASS actual Windows job: one process, 768 MiB commit bound, 1 GiB allocation rejected, smaller allocation recovered\n";
    return 0;
}
