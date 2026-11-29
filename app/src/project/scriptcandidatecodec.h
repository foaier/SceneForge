#pragma once

#include <QString>
#include <QStringList>

namespace sceneforge::project {

// 剧本多候选任务的持久化格式，供任务恢复和人工采纳共用。
bool encodeScriptCandidates(const QStringList& candidates,
                            int selectedIndex,
                            QString* encoded,
                            QString* errorMessage = nullptr,
                            const QString& acceptedText = QString());
bool decodeScriptCandidates(const QString& encoded,
                            QStringList* candidates,
                            int* selectedIndex,
                            QString* errorMessage = nullptr,
                            QString* acceptedText = nullptr);

} // namespace sceneforge::project
