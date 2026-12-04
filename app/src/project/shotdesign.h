#pragma once

#include <QJsonObject>
#include <QString>

namespace sceneforge::project {

// 专业字段和自然语言画面描述并存；空文本及零时长表示尚未决定。
struct ShotDesign final {
    QString shotSize;
    QString composition;
    QString cameraAngle;
    QString cameraMovement;
    QString subject;
    QString action;
    QString emotion;
    QString soundNotes;
    QString visualToneDeviation = QStringLiteral("none");
    QString visualToneDeviationReason;
    double durationSeconds = 0;
    bool operator==(const ShotDesign&) const = default;
};

QJsonObject shotDesignToJson(const ShotDesign& design);
bool readShotDesign(const QJsonObject& object, ShotDesign* design, QString* error);
bool validateShotDesign(const ShotDesign& design, QString* error);

} // 命名空间 sceneforge::project
