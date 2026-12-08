#pragma once
#include "displayscopes.h"

namespace sceneforge::media {
struct DisplayScopesPlots { QImage histogram, waveform; };
// 固定图表尺寸；横轴分别是显示码值／画面水平位置，纵轴分别是对数频数／显示亮度。
bool drawDisplayScopes(const DisplayScopes& scopes, DisplayScopesPlots* plots, QString* error);
}
