#pragma once
#include <QObject>
#include <QVariantMap>

namespace sceneforge::project {
// 仅为未保存的遮罩编辑提供校验、插值和形状示意，不持有或写入作品。
class MaskGeometryController final : public QObject {
    Q_OBJECT
public:
    explicit MaskGeometryController(QObject* parent = nullptr) : QObject(parent) {}
    Q_INVOKABLE QVariantMap sample(const QVariantMap& value, double frame, double firstFrame, double endFrame, double aspect) const;
    Q_INVOKABLE QVariantMap newContour(const QString& kind) const;
};
}
