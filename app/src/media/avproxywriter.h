#pragma once
#include "videoproxyplan.h"
#include <memory>

struct AVFrame;
namespace sceneforge::media {
// 仅写入独占暂存文件；失败自动清理自己创建的文件，成功由调用者核验后发布。
class AvProxyWriter final {
public:
    AvProxyWriter(const QString& temporaryPath, const DecodedStreamProbe& source, const VideoProxyPlan& plan,
        qint64 maximumBytes, const std::atomic_bool& cancelled);
    ~AvProxyWriter();
    AvProxyWriter(const AvProxyWriter&) = delete;
    AvProxyWriter& operator=(const AvProxyWriter&) = delete;
    void append(const AVFrame* frame);
    void finish();
    void publish(const QString& destination);
private:
    struct State;
    std::unique_ptr<State> m;
};
} // 命名空间 sceneforge::media
