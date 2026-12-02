#include "trash.h"

#include <QFile>

namespace sceneforge::platform {

bool moveToTrash(const QString& path, QString* error)
{
    QFile source(path);
    if (!source.moveToTrash()) {
        if (error) *error = source.errorString();
        return false;
    }
    if (error) error->clear();
    return true;
}

} // 命名空间 sceneforge::platform
