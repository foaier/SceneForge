#pragma once

#include "documentimport.h"

namespace sceneforge::documents {

// 候选与正式作品分开保存；恢复只使用资料库内受控路径，不信任 JSON 中的路径。
class ImportDraftStore final {
public:
    static QString directory(const QString& library, const QString& id, bool create);
    static bool save(const QString& library, const ScriptImport& input, QString* error);
    static bool load(const QString& library, const QString& id, ScriptImport* input, QString* error);
    static QVariantList list(const QString& library);
    static bool discard(const QString& library, const QString& id, QString* error);
};

} // 命名空间 sceneforge::documents
