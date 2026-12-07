#pragma once

#include <Mlt.h>
#include <QString>
#include <memory>

namespace sceneforge::probe {

// 效果代表场景只使用独立样例；不作为作品时间线或产品接口。
std::unique_ptr<Mlt::Producer> effectGraph(Mlt::Profile &settings, const QString &directory,
                                         const QString &scenario);

} // 命名空间 sceneforge::probe
