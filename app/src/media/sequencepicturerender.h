#pragma once
#include "sequencepicture.h"
#include <functional>
#include <memory>

namespace sceneforge::media {
// 仅供独立工作进程调用；完成后以重命名发布，既有目标和部分结果均不覆盖。
bool writeSequencePicturePreview(const SequencePictureRequest& request, const QString& destination,
    std::shared_ptr<std::atomic_bool> cancelled, SequencePictureReceipt* output, QString* error,
    const std::function<void(qint64, qint64)>& progress = {});
} // 命名空间 sceneforge::media
