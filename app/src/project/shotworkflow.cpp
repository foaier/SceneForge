#include "shotworkflow.h"

#include <QCoreApplication>
#include <QVariantMap>
#include <array>
#include <algorithm>

namespace sceneforge::project {
namespace {
struct WorkflowEntry {
    const char* key;
    const char* label;
};
constexpr std::array entries{
    WorkflowEntry{"to_design", QT_TRANSLATE_NOOP("ShotWorkflow", "待设计")},
    WorkflowEntry{"to_generate", QT_TRANSLATE_NOOP("ShotWorkflow", "待生成")},
    WorkflowEntry{"to_review", QT_TRANSLATE_NOOP("ShotWorkflow", "待审核")},
    WorkflowEntry{"confirmed", QT_TRANSLATE_NOOP("ShotWorkflow", "已确认")},
    WorkflowEntry{"redo", QT_TRANSLATE_NOOP("ShotWorkflow", "需重做")},
    WorkflowEntry{"archived", QT_TRANSLATE_NOOP("ShotWorkflow", "已归档")}
};
} // 匿名命名空间

bool isShotWorkflowStatus(const QString& status)
{
    return std::any_of(entries.cbegin(), entries.cend(), [&](const auto& entry) {
        return status == QLatin1String(entry.key);
    });
}

QVariantList shotWorkflowChoices()
{
    QVariantList choices;
    for (const auto& entry : entries) {
        choices.append(QVariantMap{{QStringLiteral("key"), QString::fromLatin1(entry.key)},
            {QStringLiteral("label"), QCoreApplication::translate("ShotWorkflow", entry.label)}});
    }
    return choices;
}

} // 命名空间 sceneforge::project
