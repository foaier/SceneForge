#include "processmetrics.h"
#include "probechecks.h"

#include <QJsonArray>
#include <QString>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>

#include <array>
#include <vector>

namespace sceneforge::probe {

QJsonObject processMetrics(bool includeModules)
{
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    const HANDLE process = GetCurrentProcess();
    require(GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memory), sizeof(memory)),
            "process memory unavailable");
    DWORD handles = 0;
    require(GetProcessHandleCount(process, &handles), "process handle count unavailable");
    QJsonObject result{{"privateBytes", static_cast<qint64>(memory.PrivateUsage)},
                      {"workingSetBytes", static_cast<qint64>(memory.WorkingSetSize)},
                      {"peakWorkingSetBytes", static_cast<qint64>(memory.PeakWorkingSetSize)},
                      {"handles", static_cast<qint64>(handles)}};
    if (includeModules) {
        std::vector<HMODULE> modules(2048);
        DWORD required = 0;
        require(EnumProcessModules(process, modules.data(), static_cast<DWORD>(modules.size() * sizeof(HMODULE)), &required)
                    && required <= modules.size() * sizeof(HMODULE), "loaded module inventory unavailable");
        QJsonArray paths;
        for (std::size_t index = 0; index < required / sizeof(HMODULE); ++index) {
            std::array<wchar_t, 32768> name{};
            const DWORD size = GetModuleFileNameExW(process, modules[index], name.data(), static_cast<DWORD>(name.size()));
            require(size > 0 && size < name.size(), "loaded module path truncated");
            paths.append(QString::fromWCharArray(name.data(), static_cast<qsizetype>(size)));
        }
        result.insert("modules", paths);
    }
    return result;
}

} // 命名空间 sceneforge::probe
