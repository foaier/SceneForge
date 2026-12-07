#pragma once
#include "editsequence.h"
#include <QByteArray>

namespace sceneforge::project {
// 内部版本化交换边界；失败时保留调用方原对象，不接受未知字段或隐式类型转换。
bool encodeEditSequence(const EditSequenceDraft& sequence, QByteArray* output, QString* error);
bool decodeEditSequence(const QByteArray& input, EditSequenceDraft* output, QString* error);
}
