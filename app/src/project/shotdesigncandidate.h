#pragma once

#include "shotdesign.h"

#include <QJsonArray>
#include <QList>
#include <QString>

namespace sceneforge::project {

struct ShotDraft;

struct ShotDesignCandidateDraft {
    QString id;
    QString title;
    QString description = QStringLiteral("");
    ShotDesign design;
    QString status = QStringLiteral("candidate");
    QString createdAt;
};

// 镜头设计候选与当前采用的镜头设计并存，便于比较、拒绝和再次采用。
bool validateShotDesignCandidates(const QList<ShotDesignCandidateDraft>& candidates, QString* error);
QJsonArray shotDesignCandidatesToJson(const QList<ShotDesignCandidateDraft>& candidates);
bool readShotDesignCandidates(const QJsonArray& value,
                              QList<ShotDesignCandidateDraft>* candidates,
                              QString* error);
void regenerateShotDesignCandidateIds(ShotDraft* shot);

} // 命名空间 sceneforge::project
