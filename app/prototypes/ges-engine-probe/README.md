# GStreamer Editing Services 独立原型

用于 [DEV-009](../../../docs/development/media-engine-evaluation.md) 的成熟引擎候选对比。与 MLT 使用同一组原创 FFV1/H.264 文件、独立 FFmpeg RGBA 参考和裁剪/空白安排；不加入产品主构建，不改作品数据。

2026-12-07 已完成独立构建与首次真实文件验证：最新 CTest **10/13**，28.33 秒。三种解码路径的帧身份/时间戳、原始 YUV 时间线及失败后的新会话通过，三项像素对照仍失败。不是产品引擎选型或完整时间线验收。

## 固定来源

- GStreamer/GES 官方 MinGW x86_64 SDK 1.28.0；[固定下载](https://gstreamer.freedesktop.org/data/pkg/windows/1.28.0/mingw/gstreamer-1.0-mingw-x86_64-1.28.0.exe)。整包 936,298,351 字节，SHA-256 `4b09980d3bdc2855704e2521a1b7fe81a3a3505955f8e859f684c61a58101cef`，对应官方 `.sha256sum`。
- SDK 使用 Inno Setup。已核对 Cerbero `e23db83e5a27f1c552e2e664d62435aa2a019f74` 的 `data/inno/base.iss` 与 `cerbero/packages/windows/inno_setup.py`：`/PORTABLE=1` 使 `is_admin_install` 返回 false，关闭管理组件、环境/注册表任务和卸载注册。
- `prepare.py` 默认只下载并核验；显式 `--extract-portable` 以 `/CURRENTUSER /PORTABLE=1 /TASKS= /VERYSILENT /NORESTART` 解出到忽略的 `app/build/media-deps/`。日志、来源证据和 receipt 同处该目录；拒绝覆盖已有 SDK 目录。没有执行系统范围安装、注册插件或改用户 PATH。
- 官方整包含多种插件及依赖，不能用 GES 主库的 LGPL 声明覆盖全部内容。当前只作为独立实验依赖，尚未批准产品分发；实际使用插件声明见下文，最终依赖清单仍待产品方案确定后核对。

实际便携展开退出 0，日志确认 portable mode；初次校验误用了 `include/ges-1.0`，故保留原 `extracted=false` 收据。真实头文件在 `include/gstreamer-1.0/ges`；修正路径后用 `--verify-portable` 只读核对，不重新展开。独立 verification 记录入口文件摘要及日志中 5,670 个目标均在构建目录内，原失败收据未覆盖。日志显示无管理权限、无重启，安装器曾在系统临时目录自解包并只读探测 VS；没有安装桌面程序或启用全局环境任务。

官方 SDK 的 `libstdc++-6.dll` 使用 UCRT，Qt MinGW 13.1 的同名库使用 MSVCRT。初次动态混用在 `std::string` 析构发生 `0xc0000374`，GDB 和导入表证据保留。独立原型现静态链接自身编译器运行库，只通过 GES/GStreamer C API 操作由库管理的对象；不能将该解决方式当作现有 Qt 产品可直接进程内混用 SDK 的证据。

## 复现入口

```powershell
$gesPython = 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'
$env:PATH = 'E:/Qt/Tools/mingw1310_64/bin;E:/Qt/Tools/Ninja;' + $env:PATH
& $gesPython app/prototypes/ges-engine-probe/prepare.py
& $gesPython app/prototypes/ges-engine-probe/prepare.py --extract-portable
# 已展开的目录仅复核，不重复运行 --extract-portable。
& $gesPython app/prototypes/ges-engine-probe/prepare.py --verify-portable
& $gesPython app/prototypes/ges-engine-probe/make-fixtures.py --ffmpeg app/build/media-deps/ffmpeg-855357352/ffmpeg-n8.1.4-6-gb017be31ff-win64-lgpl-shared-8.1/bin/ffmpeg.exe
& 'E:/Program Files/CMake/bin/cmake.exe' -S app/prototypes/ges-engine-probe -B app/build/ges-engine-probe -G Ninja -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe
& 'E:/Program Files/CMake/bin/cmake.exe' --build app/build/ges-engine-probe --parallel 4
& 'E:/Program Files/CMake/bin/ctest.exe' --test-dir app/build/ges-engine-probe -V --output-on-failure
```

必须先按 MLT 原型的 `make-fixtures.py` 生成共同资料，再生成本目录的高对比帧号资料。当前只验证只读视频序列：两个实际裁剪、五帧空白、40 帧/25 fps；视频送 appsink，音频 sink 显式使用 fakesink。没有播放窗口或声音输出；通过不代表设备播放、四路、代理、混音、HDR、效果、导出恢复或产品时间线完成。GStreamer 插件登记缓存（不是 Windows 注册表）和搜索范围仅作用于原型进程。

## 实际结果与边界

| 检查 | 最终结果 |
|---|---|
| `ffv1_markers` | 120 次乱序定位，八区帧号、空白、透明度和时间戳通过；实际 `avdec_ffv1` |
| `h264_markers` | 同上，实际默认 `d3d11h264dec`，7.33 秒；不是实时吞吐基准 |
| `h264_markers_software` | 同上，测试进程明确提升 `avdec_h264` 优先级，2.48 秒；未修改系统或产品选项 |
| `lifecycle` | 缺失素材明确失败；随后三次新建/释放，越界定位拒绝，六个裁剪/空白端点正确；不覆盖同路径资产缓存刷新 |
| `raw_ffv1`、`raw_h264`、`raw_h264_software` | 两个源各 75 帧，原始 YUV 采样/PTS 全部精确；分别记录有限/未知范围协商；只验证解码，不验证 GES 色彩转换 |
| `ffv1`、`h264_software` | 独立 FFmpeg RGBA 对照失败：序列帧 5 绿色期望 35、实际 33，保留 ±1 容差 |
| `h264` | 同位置红色期望 33、实际 45；图记录显示硬件解码 NV12 的范围未知，软件 I420 为有限范围。未确认全部根因，未以匹配时间戳掩盖色差 |

定位需清理旧预卷结果并等待本次 `ASYNC_DONE`；单看 `get_state` 会提前拿到上一张画面。旧总线错误明确传播。帧号资料的每帧先经独立 FFmpeg 验证，灰阶码字用于区分帧身份；它不作为颜色正确性的断言。初版空白误要求 RGB 精确为 0，实际为 1，已统一到既有 RGBA 的 ±1 舍入范围；三项完整像素对照仍真实失败；raw 解码三项和生命周期检查已通过，没有放宽到通过或标为预期失败。

前一轮日志 `app/build/rfc005-ges-raw-final-20261207.txt`，构建 `rfc005-ges-raw-build-20261207.txt`。初次运行库崩溃、定位旧帧、空白断言和颜色协商日志均保留。可设置 `GST_DEBUG_DUMP_DOT_DIR` 输出实际管线图；颜色诊断保存在构建目录 `color-graphs/`。全部测试将 GLib critical 作为失败，记录实际元素、插件、版本和许可声明；未声明的内建 GES 元素仍显示 unknown，不能据此自动批准许可。

实际解码涉及 libav/d3d11，另有 nle、compositor、matroska/isomp4、playback、videoconvertscale 等，日志中的插件声明为 LGPL。SDK 自带的 FFmpeg 许可记录为 LGPL-2.1-or-later，GES 为 LGPL-2.0-or-later；整包还带有 x264/x265 等 GPL 组件。因此这些声明和原型范围不能替代最终模块、依赖及分发审查。后续比较仍需补齐音频、设备/Qt、色彩解释、复杂组合和打包路线。


新增 `timeline_yuv_ffv1`、`timeline_yuv_h264` 和 `timeline_yuv_h264_software`：与上述 RGBA 相同的 GES 裁剪/空白安排，但明确协商 I420 输出；两份原件独立 FFmpeg 的中心 Y/U/V 参考用于逐样本核对，每项 120 次乱序定位及 PTS 精确。此路径不经过 RGB 显示转换，不能关闭颜色验收，也不能由中心采样推出所有像素正确。

专项 `rfc005-ges-timeline-yuv-first-20261207.txt` **3/3**、14.64 秒；共享预览改动后的完整回归 `rfc005-ges-timeline-yuv-final-20261207.txt` **10/13**、28.33 秒，原三项 RGBA 仍失败，容差未改。复现用上述完整 CTest 命令，专项可加 `-R '^GesEngine_timeline_yuv_' -j 1`。

原型构建目录的 `ges-color-isolation-sivf87k2/result.json` 记录绕过 GES、软件解码与单个 videoconvert 的实际命令和两种格式各 75 帧对照，最大差 3；`ges-converter-precision-lbsnzfsf/result.json` 记录禁用抖动仍差 3、RGBA64_LE/AYUV64 中间格式仍差 2。该证据把问题进一步收敛到转换边界，没有更改产品后端或给像素增加补偿偏移；HDR/彩色与硬件未知范围仍需单独验证。
