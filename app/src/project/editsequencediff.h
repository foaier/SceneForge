#pragma once
#include "editsequence.h"
#include <QVariantList>

namespace sceneforge::project {
QVariantList compareSequenceContents(const EditSequenceDraft& before, const EditSequenceDraft& after);
} // 命名空间 sceneforge::project
