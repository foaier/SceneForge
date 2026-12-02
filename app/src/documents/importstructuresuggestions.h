#pragma once

#include <QVariantList>

namespace sceneforge::documents {

// 只提出有原文依据的结构候选；不改原文、采用范围或人工核对状态。
QVariantList suggestImportStructure(const QVariantList& blocks);

} // 命名空间 sceneforge::documents
