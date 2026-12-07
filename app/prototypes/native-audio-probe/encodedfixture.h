#pragma once
#include <QString>
// 仅测试使用：由系统编码器生成原创静音样例，不读取用户媒体。
bool writeEncodedSilence(const QString& path, bool mp3, QString* error);
