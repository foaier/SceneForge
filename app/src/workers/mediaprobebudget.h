#pragma once
#include <QString>

// 独立探测进程在读取媒体前建立内存/子进程限制；失败时不继续解码。
bool applyMediaProbeBudget(QString* error);
