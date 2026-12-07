#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <chrono>
#include <iostream>
#include <memory>
#include <windows.h>
#include <dxgi1_2.h>

namespace {
template<typename T> struct ReleaseCom {
    void operator()(T *object) const noexcept { if (object) object->Release(); }
};
template<typename T> using Com = std::unique_ptr<T, ReleaseCom<T>>;

QString hresult(HRESULT value)
{
    return QStringLiteral("0x%1").arg(quint32(value), 8, 16, QLatin1Char('0'));
}

QJsonObject sampleOutput(IDXGIOutput &output)
{
    DXGI_OUTPUT_DESC description{};
    const auto described = output.GetDesc(&description);
    QJsonObject result{{QStringLiteral("descriptionResult"), hresult(described)}};
    if (FAILED(described)) return result;
    const auto rectangle = description.DesktopCoordinates;
    result.insert(QStringLiteral("device"), QString::fromWCharArray(description.DeviceName));
    result.insert(QStringLiteral("attached"), bool(description.AttachedToDesktop));
    result.insert(QStringLiteral("rectangle"), QJsonArray{qint64(rectangle.left), qint64(rectangle.top),
                                                        qint64(rectangle.right), qint64(rectangle.bottom)});
    QJsonArray samples;
    int validCallbacks = 0;
    int failed = 0;
    int tooFast = 0;
    // 与 Qt 6.11.2 的同步服务使用同一判定，独立记录系统的实际返回值及等待时间。
    for (int sample = 0; sample < 32; ++sample) {
        const auto start = std::chrono::steady_clock::now();
        const auto status = output.WaitForVBlank();
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count();
        if (FAILED(status)) ++failed;
        else if (elapsed <= 1'000'000) ++tooFast;
        else ++validCallbacks;
        samples.append(QJsonObject{{QStringLiteral("result"), hresult(status)},
                                  {QStringLiteral("nanoseconds"), qint64(elapsed)}});
        // 失败或过快时同样限速，不能让诊断忙循环占满处理器。
        if (FAILED(status) || elapsed <= 1'000'000) Sleep(17);
    }
    result.insert(QStringLiteral("samples"), samples);
    result.insert(QStringLiteral("wouldNotifyQt"), validCallbacks);
    result.insert(QStringLiteral("failedWaits"), failed);
    result.insert(QStringLiteral("tooFastWaits"), tooFast);
    return result;
}
} // 匿名命名空间

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (application.arguments().size() != 2) return 2;
    IDXGIFactory1 *rawFactory = nullptr;
    const auto status = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&rawFactory));
    Com<IDXGIFactory1> factory(rawFactory);
    QJsonObject report{{QStringLiteral("factoryResult"), hresult(status)},
                       {QStringLiteral("remoteSession"), bool(GetSystemMetrics(SM_REMOTESESSION))},
                       {QStringLiteral("displayCount"), GetSystemMetrics(SM_CMONITORS)}};
    if (FAILED(status) || !factory) return 1;
    QJsonArray adapters;
    for (UINT index = 0; index < 16; ++index) {
        IDXGIAdapter1 *rawAdapter = nullptr;
        const auto enumerated = factory->EnumAdapters1(index, &rawAdapter);
        if (enumerated == DXGI_ERROR_NOT_FOUND) break;
        Com<IDXGIAdapter1> adapter(rawAdapter);
        if (FAILED(enumerated) || !adapter) return 1;
        DXGI_ADAPTER_DESC1 description{};
        if (FAILED(adapter->GetDesc1(&description))) return 1;
        QJsonObject row{{QStringLiteral("index"), int(index)},
                        {QStringLiteral("description"), QString::fromWCharArray(description.Description)},
                        {QStringLiteral("vendorId"), int(description.VendorId)},
                        {QStringLiteral("deviceId"), int(description.DeviceId)},
                        {QStringLiteral("luidLow"), qint64(description.AdapterLuid.LowPart)},
                        {QStringLiteral("luidHigh"), qint64(description.AdapterLuid.HighPart)}};
        QJsonArray outputs;
        for (UINT outputIndex = 0; outputIndex < 16; ++outputIndex) {
            IDXGIOutput *rawOutput = nullptr;
            const auto found = adapter->EnumOutputs(outputIndex, &rawOutput);
            if (found == DXGI_ERROR_NOT_FOUND) break;
            Com<IDXGIOutput> output(rawOutput);
            if (FAILED(found) || !output) return 1;
            outputs.append(sampleOutput(*output));
        }
        row.insert(QStringLiteral("outputs"), outputs);
        adapters.append(row);
    }
    report.insert(QStringLiteral("adapters"), adapters);
    report.insert(QStringLiteral("status"), QStringLiteral("measured"));
    QSaveFile destination(application.arguments()[1]);
    const auto json = QJsonDocument(report).toJson();
    if (!destination.open(QIODevice::WriteOnly) || destination.write(json) != json.size() || !destination.commit()) return 1;
    std::cout << "MEASURED DXGI output wait signals; this is not a rendering acceptance result\n";
    return 0;
}
