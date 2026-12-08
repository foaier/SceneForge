#pragma once
#include <QImage>
#include <array>
#include <atomic>
namespace sceneforge::media {
bool warpMotionFrame(const QImage& input, const std::array<double,6>& transform, QImage* output,
    QString* error, const std::atomic_bool* cancelled = nullptr);
}
