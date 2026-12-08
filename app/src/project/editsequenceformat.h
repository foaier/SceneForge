#pragma once

#include "editsequence.h"
#include <QStringList>

namespace sceneforge::project {

struct SequenceFormat {
    int width = 1920, height = 1080, channels = 2;
    media::FrameRate frameRate;
};

// 不改变原版本、素材入出点或声音/字幕采样位置。成功结果由既有编辑事务提交。
bool planSequenceFormat(const EditSequenceDraft& source, const SequenceFormat& format,
                        EditSequenceDraft* result, QStringList* notices, QString* error);

} // 命名空间 sceneforge::project
