#pragma once

#include <QString>
#include <QVariantList>

namespace sceneforge::documents {

// 导入审核结果只由人工确认入口交付；原文、修订和未采用内容保存在审核记录中。
struct ScriptImport {
    QString id;
    QString projectId;
    QString episodeId;
    QString targetFingerprint;
    QString sourceName;
    QString format;
    QString sha256;
    QString temporarySource;
    QVariantList blocks;
    QVariantList warnings;
    bool newProject = false;
    QString projectTitle;
    QString projectType = QStringLiteral("single_short");
    // 每个计划项使用稳定集身份；新增集在最终确认前不进入作品。
    QVariantList episodePlan;
};

struct ImportRecord {
    QString id;
    QString episodeId;
    QString sourceName;
    QString relativePath;
    QString sha256;
    QString reportJson;
    QString createdAt;
};

} // 命名空间 sceneforge::documents
