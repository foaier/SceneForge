#pragma once

#include "voiceprofile.h"
#include <QSqlDatabase>

namespace sceneforge::project {
bool createVoiceProfileTable(const QSqlDatabase& database, QString* error);
bool loadVoiceProfiles(const QSqlDatabase& database, QList<VoiceProfileDraft>* profiles, QString* error);
// 由作品仓库的外层事务统一提交，失败时不得单独保留部分设定。
bool saveVoiceProfiles(const QSqlDatabase& database, const QList<VoiceProfileDraft>& profiles, QString* error);
} // 命名空间 sceneforge::project
