#pragma once

#include <QString>
#include <QDateTime>

namespace sceneforge::project {

struct ProjectInfo {
    QString id;
    QString name;
    QString path;
    QString projectType = QStringLiteral("single_short");
    QString contentStatus = QStringLiteral("draft");
    bool archived = false;
    QDateTime lastSavedAt;
};

} // 命名空间 sceneforge::project
