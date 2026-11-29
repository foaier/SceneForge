#include "scriptcatalog.h"

namespace sceneforge::project::scriptcatalog {

QStringList blockTypes()
{
    return {
        QStringLiteral("unstructured_text"), QStringLiteral("scene_heading"),
        QStringLiteral("scene_description"), QStringLiteral("action"),
        QStringLiteral("character"), QStringLiteral("dialogue"),
        QStringLiteral("parenthetical"), QStringLiteral("narration"),
        QStringLiteral("voice_over"), QStringLiteral("sound_effect"),
        QStringLiteral("music"), QStringLiteral("transition")
    };
}

bool isBlockType(const QString& blockType)
{
    return blockTypes().contains(blockType);
}

QStringList versionTypes()
{
    return {
        QStringLiteral("original"), QStringLiteral("translation"),
        QStringLiteral("generated_candidate"), QStringLiteral("user_edit"),
        QStringLiteral("confirmed"), QStringLiteral("archived")
    };
}

bool isVersionType(const QString& versionType)
{
    return versionTypes().contains(versionType);
}

QStringList versionStatuses()
{
    return {QStringLiteral("draft"), QStringLiteral("confirmed"),
            QStringLiteral("archived"), QStringLiteral("candidate")};
}

bool isVersionStatus(const QString& status)
{
    return versionStatuses().contains(status);
}

} // namespace sceneforge::project::scriptcatalog
