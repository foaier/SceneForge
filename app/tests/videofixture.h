#pragma once
#include <QString>

// 测试专用的原创纯色视频，不属于产品的视频编码能力。
bool writeVideoFixture(const QString& path, QString* error, bool rec709 = false);
// 明亮、带移动色块的原创机位样例，用于核对界面实际显示而非仅验证黑场。
bool writePatternVideoFixture(const QString& path, QString* error, int pattern);
// 有几何真值的运动纹理，末尾完全遮挡，用于真实分析交互的完成和丢失分支。
bool writeMotionVideoFixture(const QString& path, QString* error, bool region);
