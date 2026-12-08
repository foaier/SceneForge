#include "../src/project/graphicanimation.h"
#include <QCoreApplication>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
using namespace sceneforge::media;
namespace {
void require(bool ok,const char* message,std::source_location at=std::source_location::current())
{ if (!ok) throw std::runtime_error(std::to_string(at.line())+": "+message); }
void near(double actual,double expected) { require(std::abs(actual-expected)<1e-10,"animation value differs from independent reference"); }
void curves()
{
    auto animation=defaultGraphicAnimation(); GraphicAnimationPose pose; QString error;
    require(evaluateGraphicAnimation(animation,{0,1},&pose,&error) && pose==GraphicAnimationPose{},"default pose");
    animation.parameters["offsetX"].keys={{{1001,24000},-.5,"linear"},{{1001,2400},.5,"hold"}};
    animation.parameters["rotation"].keys={{{0,1},0,"smooth"},{{1,1},720,"linear"}};
    animation.parameters["opacity"].keys={{{0,1},.2,"hold"},{{1,1},.8,"linear"}};
    animation.parameters["scaleX"].value=-2;
    for (int frame=1;frame<=10;++frame) {
        const auto time=frameBoundary(frame,{24000,1001});
        require(evaluateGraphicAnimation(animation,time,&pose,&error),"fractional evaluation");
        near(pose.offsetX,-.5+double(frame-1)/9); near(pose.scaleX,-2);
        const double t=double(frame)*1001/24000; near(pose.rotation,720*t*t*(3-2*t)); near(pose.opacity,.2);
    }
    require(evaluateGraphicAnimation(animation,{1,1},&pose,&error),"hold at exact key"); near(pose.opacity,.8); near(pose.rotation,720);
    require(evaluateGraphicAnimation(animation,{-1,24000},&pose,&error),"negative rounding remainder"); near(pose.offsetX,-.5);
    const auto previous=animation; animation.enabled=false;
    require(evaluateGraphicAnimation(animation,{1,2},&pose,&error) && pose==GraphicAnimationPose{},"disable identity"); animation=previous;
    GraphicAnimation trimmed; require(trimGraphicAnimation(animation,{1001,8000},&trimmed,&error),"trim");
    GraphicAnimationPose full, sliced;
    require(evaluateGraphicAnimation(animation,{1001,4800},&full,&error)
        && evaluateGraphicAnimation(trimmed,{1001,12000},&sliced,&error) && full==sliced,"trim restarted curve");
    GraphicAnimation restored; require(trimGraphicAnimation(trimmed,{-1001,8000},&restored,&error) && restored==animation,"extend did not restore phase");
    require(!trimGraphicAnimation(animation,{-1,25},&restored,&error) && restored==animation,"negative source time accepted");
    std::cout << "PASS fractional times, independent interpolation, hold boundaries, multirotation, flip, disable and trim phase\n";
}
void exactOrderAndFailures()
{
    auto animation=defaultGraphicAnimation(); QString error; GraphicAnimationPose output; output.rotation=17;
    // 这两项时间在 64 位 double 中会舍入到同值，顺序仍须按有理数正确辨别。
    const FrameBoundary a{43199999999999999LL,500000000000LL},b{86399999999913599LL,999999999999LL};
    require(validFrameBoundary(a) && validFrameBoundary(b),"large exact fixture");
    animation.parameters["opacity"].keys={{a,.2,"hold"},{b,.8,"linear"}};
    require(validateGraphicAnimation(animation,&error),"exact key order falsely rejected");
    require(evaluateGraphicAnimation(animation,a,&output,&error),"exact first key"); near(output.opacity,.2);
    require(evaluateGraphicAnimation(animation,b,&output,&error),"exact last key"); near(output.opacity,.8);
    // 连续的大分母产生约 1e-24 秒的间隔，求值不允许出现 0/0 或把中点吸附到端点。
    animation.parameters["opacity"].keys={{{1,999999999999LL},0,"linear"},{{1,999999999997LL},1,"linear"}};
    require(evaluateGraphicAnimation(animation,{1,999999999998LL},&output,&error),"closely spaced rational interpolation");
    near(output.opacity,.5*999999999997.L/999999999998.L);
    for (int mutation=0;mutation<8;++mutation) {
        auto broken=defaultGraphicAnimation(); auto& curve=broken.parameters["opacity"];
        if (mutation==0) curve.keys={{{1,1},.2,"linear"},{{0,1},.8,"linear"}};
        if (mutation==1) curve.keys={{{0,1},.2,"linear"},{{0,1},.8,"linear"}};
        if (mutation==2) curve.keys={{{2,2},.2,"linear"}};
        if (mutation==3) curve.value=std::numeric_limits<double>::quiet_NaN();
        if (mutation==4) curve.keys={{{0,1},.2,"unknown"}};
        if (mutation==5) broken.parameters.remove("scaleX");
        if (mutation==6) broken.parameters["extra"]={};
        if (mutation==7) { broken.enabled=false; curve.value=2; }
        const auto before=output;
        require(!evaluateGraphicAnimation(broken,{0,1},&output,&error) && output==before && !error.isEmpty(),"invalid animation changed output");
    }
    animation=defaultGraphicAnimation(); animation.offset={86400,1}; const auto before=output;
    require(!evaluateGraphicAnimation(animation,{1,1},&output,&error) && output==before,"time overflow");
    std::cout << "PASS exact large-denominator order, invalid/duplicate keys, NaN, unknown fields, disabled validation and output preservation\n";
}
}
int main(int argc,char** argv)
{
    QCoreApplication application(argc,argv);
    try { curves(); exactOrderAndFailures(); return 0; }
    catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
