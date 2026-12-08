#pragma once
#include "sequencegraphic.h"
#include <QJsonArray>

namespace sceneforge::project {
QJsonArray sequenceGraphicsJson(const QList<SequenceGraphicTrack>& tracks);
// 严格字段解码；失败抛出异常，由外层序列编解码统一保留原输出。
QList<SequenceGraphicTrack> readSequenceGraphics(const QJsonArray& tracks, bool imagesAllowed = false, bool animationAllowed = false);
} // 命名空间 sceneforge::project
