#pragma once

#include <QVariantMap>

namespace sceneforge::project {

// 提示身份包含规则、稳定对象及依据摘要，依据变化后重新等待人工复核。
QVariantMap qualityFinding(const QString& code, const QString& scopeId,
                           const QString& location, const QString& title,
                           const QString& reason, const QString& suggestion,
                           const QString& fingerprint, const QVariantMap& reviewedStatuses);

} // 命名空间 sceneforge::project
