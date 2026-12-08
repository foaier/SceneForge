#pragma once
#include "sequenceinputs.h"
#include <QJsonArray>

namespace sceneforge::project {
bool resolveSequenceImage(const ProjectDraft& draft, const SequenceImageSource& source, QVariantMap* asset, QString* error);
bool collectSequenceImages(const ProjectDraft& draft, SequenceInputPlan* plan, QJsonArray* context, QString* error);
} // 命名空间 sceneforge::project
