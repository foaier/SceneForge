#pragma once
#include <QByteArray>
#include <QSize>
#include <QRect>
#include <memory>

namespace sceneforge::media {
struct SequenceDisplayInput {
    int width = 0, height = 0;
    int matrix = 0, primaries = 0, transfer = 0, range = 0, chroma = 0;
    int aspectNumerator = 1, aspectDenominator = 1;
};
// 已核验 YUV 输入转换为全范围 sRGB/Rec.709 原色，并按显示比例居中留黑边。
// HDR 固定采用 100 nit 参考和 1000 nit 峰值策略，不推断 HDR 显示器能力。
class SequenceDisplayTransform final {
public:
    SequenceDisplayTransform(const SequenceDisplayInput& input, int outputWidth, int outputHeight, QSize canvasSize = {});
    ~SequenceDisplayTransform();
    QByteArray convert(const unsigned char* yuv420p10);
    QString description() const;
    QRect contentArea() const;
private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // 命名空间 sceneforge::media
