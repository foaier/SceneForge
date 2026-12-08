#include "motionframe.h"
#include <QColorSpace>
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace sceneforge::media {
bool warpMotionFrame(const QImage& input, const std::array<double,6>& m, QImage* output, QString* error, const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64 || input.width() > 8192 || input.height() > 8192
        || qint64(input.width())*input.height() > 16LL*1024*1024
        || !std::all_of(m.begin(),m.end(),[](double v) { return std::isfinite(v) && std::abs(v) <= 10000; })
        || m[0]*m[4]-m[1]*m[3] < 1e-6) return fail(QStringLiteral("运动映射需要有效的 16 位画面与可逆变换。"));
    if (cancelled && cancelled->load()) return fail(QStringLiteral("运动画面处理已取消。"));
    const std::array<double,6> identity{1,0,0,0,1,0};
    bool unchanged = true; for (int i = 0; i < 6; ++i) unchanged = unchanged && std::abs(m[i]-identity[i]) < 1e-12;
    if (unchanged) { *output = input; return true; }
    QImage result(input.size(),QImage::Format_RGBA64); result.setColorSpace(input.colorSpace()); result.fill(Qt::transparent);
    QPainter painter(&result); if (!painter.isActive()) return fail(QStringLiteral("无法分配稳定画面。"));
    const double width = input.width(), height = input.height();
    QTransform matrix(m[0],m[3]*height/width,m[1]*width/height,m[4],m[2]*width,m[5]*height);
    const auto integral = [](double v) { return std::abs(v-std::round(v)) < 1e-10; };
    if (integral(matrix.m11()) && integral(matrix.m12()) && integral(matrix.m21()) && integral(matrix.m22())
        && integral(matrix.dx()) && integral(matrix.dy()) && std::abs(matrix.determinant()-1) < 1e-10) {
        matrix = QTransform(std::round(matrix.m11()),std::round(matrix.m12()),std::round(matrix.m21()),std::round(matrix.m22()),std::round(matrix.dx()),std::round(matrix.dy()));
    } else painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setTransform(matrix); painter.setCompositionMode(QPainter::CompositionMode_Source); painter.drawImage(0,0,input); painter.end();
    if (cancelled && cancelled->load()) return fail(QStringLiteral("运动画面处理已取消。"));
    *output = std::move(result); return true;
}
}
