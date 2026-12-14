# 专业媒体引擎独立原型

用于 RFC-005 的实际多镜头声音预览依赖及 DEV-004 引擎决策门。完整比较、失败分析和未关闭范围见 [DEV-009](../../../docs/development/media-engine-evaluation.md)。独立原型未加入应用主构建，不更改作品数据；后续已按 [ADR-001](../../../docs/development/ADR-001-media-engine.md) 选择 MLT 为实现方向，产品适配和验收未完成。当前产品 schema 为 v35，后文 v34 记录保留对应实验当时的状态。

2026-12-06 启用屏幕原型后的 CTest 为 **17/18**，51.55 秒。2026-12-07 已增加独立解码队列、长序列、四路原件/代理及回切检查，最新分组结果见文末及 DEV-009 第 3.3 节。`MediaEngine_clock` 仍因上游 float 帧率辅助函数的采样偏差失败，没有 `WILL_FAIL`、跳过或删除断言。Windows 默认 D3D11 连续重绘失败保留；关闭垂直同步仅为原型子进程的独立对照，尚未批准产品配置。

## 文件职责

| 文件 | 职责 |
|---|---|
| `prepare.py` | 核验固定源归档及展开源码，应用两处已记录的 CMake 检测适配，在构建目录编译依赖 |
| `fetch-ffmpeg.py` | 下载固定 asset、核验 SHA-256 和展开文件；不访问系统安装目录 |
| `make-fixtures.py` | 制作原创有界视频/声音样例、记录摘要，并独立解码 H.264 作为参考 |
| `make-quad-fixtures.py` | 制作四个 1080p H.264 原件和四个 360p 代理，记录来源/帧号标记、摘要和命令 |
| `prepare-proxy-catalog.py`、`check-proxy-catalog.py` | 完整核验自产样例的帧身份/时间并登记原件/代理关系；实际错来源、帧平移、帧率和时间间隙反例 |
| `proxycatalog.*`、`proxycatalogchecks.*` | 持久来源快照、读取前后核验、引擎私有副本、失效/恢复及控制器同帧回切验证 |
| `make-color-fixtures.py`、`colorchecks.cpp`、`coloroverridechecks.cpp` | 制作并独立核对实际色彩标签，验证 10 位灰阶/元数据；保留未知矩阵码值诊断失败 |
| `colorfixture.py`、`colorexport.cpp`、`check-color-export.py` | 原创逐行彩色十位源、MLT 同色彩裁剪输出和逐样本独立验证；保留默认加载链失败，另验有条件的逐行适配及隔行拒绝 |
| `dxgiprobe.cpp`、`check-dxgi.py` | 有界测量 Windows 输出的实际同步等待；记录 HRESULT/纳秒耗时，不修改显示设置，测量完成不等于显示通过 |
| `quadprobevideo.*` | 四条独立真实文件序列的 affine 合成，支持原件或代理来源 |
| `screenframequeue.*`、`screenqueuechecks.*` | 有界解码线程、真实帧号、取消/缺失输入与容量边界验证 |
| `graphchecks.cpp` | 合成源镜头序列、四路图组合与关键帧像素检查 |
| `effectgraph.*`、`effectmain.cpp`、`effects.cmake` | 独立效果图、实际 RGBA 输出与可选分析依赖；不进入产品构建 |
| `motionanalysis.*` | 有界 OpenCV 分析、持久来源核验、无效样本处理及 MLT 跟踪/稳定渲染 |
| `effectfixtures.py`、`check-effects.py`、`analyzedmotionchecks.py` | 原创效果样例、独立像素/位移验证、重复定位、局部修正及真实错来源反例 |
| `prepare-opencv.py` | 固定 OpenCV/contrib 归档与展开源码校验，使用现有工具链构建独立分析依赖 |
| `exportprobe.*`、`check-export.py` | MLT 暂存编码、实际取消/写入失败、旧目标拒绝覆盖与独立 FFmpeg 核验后发布测试结果 |
| `filechecks.cpp` | 实际 FFV1/H.264 的裁剪、定位与四路解码合成检查 |
| `audiochecks.cpp` | 合成音/实际 WAV 混音数值及 MLT 原生采样边界诊断 |
| `framesampleclock.*`、`clockchecks.cpp` | 有理数帧到声音采样边界及独立周期/边界检查 |
| `rationalwaveproducer.*`、`rationalwavechecks.cpp` | 复用产品 WAV 读取，按准确边界预填充 MLT PCM 帧；真实长文件、多轨起点/定位及取消检查 |
| `deviceplaybackgraph.*` | 独立声音/画面图；将帧 PCM 连续读入有界设备块，核对真实镜头裁剪、空白和帧号标记 |
| `deviceplaybackchecks.cpp` | 实际设备驱动选帧，核对 PCM 后静音输出；暂停/取消/定位和读取/呈现失败后的释放检查 |
| `screensession.*` | 工作线程的独立媒体会话、单帧邮箱、设备暂停确认与释放 |
| `screencontroller.*` | GUI 会话切换、定位只采用最后请求、旧帧隔离与状态 |
| `screenframe.*`、`ScreenPreview.qml` | Qt Quick 像素呈现节点与独立原型界面，不持有解码器 |
| `screenchecks.*` | 实际鼠标操作、渲染帧号核对、GUI 停顿、取消/关闭及重绘证据 |
| `screenmain.cpp`、`screen.cmake` | 可选 GUI 目标入口、生命周期、运行结果登记与 CTest 配置 |
| `check-screen.py` | 串行原生 Windows 后端比较；保留选项/日志、核对退出码与本次 runId |
| `main.cpp`、`probechecks.h` | 单项分派、公共工厂/帧生命周期和检查辅助 |

## 固定依赖

- MLT 7.42.0，commit `11e84ecf42e1a7bc885953afa58ba35d228a76ad`；归档 SHA-256 `3dd028c1da092685a405e74113d4f8b1ef26e80ae9582153f23621c80a1c8cf3`。
- dlfcn-win32 1.4.2，commit `3b52e651f385df00045dd8966407fd9de57fc94b`；归档 SHA-256 `9e5087310074740f040238453b9cbdd6b43763c71c76492936095d23839a4bf3`；上游测试 2/2。
- 可选实际文件后端：FFmpeg-Builds asset `855357352`；SHA-256 `e049b54216721009e113c226bbe8f9f851fc3110d999cfe35f9dcb8099bcf15b`，81,596,861 字节。这是同一 `n8.1.4-6-gb017be31ff` 构建系列的 LGPLv3 shared 构建，完整 `-version` 随样例记录，未批准产品分发。旧 asset `841124846` 与 `855629929` 均已从上游删除；替换原因与精确来源见 [依赖恢复记录](../../../docs/development/media-engine-evaluation.md#2026-12-11-ffmpeg-固定资产更新)。
- 使用现有 MinGW 工具链内 iconv/pthread；真实长 PCM 适配复用产品 WAV 读取及现有 Qt Core，不安装新系统组件。下载、解压、构建和依赖暂存均在被 Git 忽略的 `app/build/`。不提交第三方归档、二进制或生成样例。

`prepare.py` 将 MLT 顶层的强制 pkg-config 检测替换为有约束的原型检查。除 Windows avformat/plus 外的所有可选模块必须关闭；第二处适配明确使用上游内置的 MIT libebur128，关闭可选 FFTW3，不探测系统 libebur128。FFmpeg 仍须通过真实头文件/库查找，不假造工具成功。除这两处 CMake 适配外，逐文件核对源归档，没有媒体算法补丁。上游弃用告警保留。

## 复现

以下命令在仓库根目录执行。Python 需支持 `tarfile` 的 `filter="data"`；本机现有 Python 3.11+ 可用。目录和工具路径按本机实际修改，不需要管理员权限。

```powershell
$probePython = 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'
$env:PATH = 'E:/Qt/6.11.2/mingw_64/bin;E:/Qt/Tools/mingw1310_64/bin;E:/Qt/Tools/Ninja;' + $env:PATH

# 只验证 core 时运行此步骤；没有 FFmpeg 文件解码能力。
& $probePython app/prototypes/media-engine-probe/prepare.py --compiler-bin E:/Qt/Tools/mingw1310_64/bin --ninja E:/Qt/Tools/Ninja/ninja.exe --cmake 'E:/Program Files/CMake/bin/cmake.exe'
cmake -S app/prototypes/media-engine-probe -B app/build/media-engine-probe -G Ninja -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe
cmake --build app/build/media-engine-probe --parallel 4
ctest --test-dir app/build/media-engine-probe -V --output-on-failure

# 增加真实编码文件后端；不与其他构建/测试并发执行。
& $probePython app/prototypes/media-engine-probe/fetch-ffmpeg.py
$probeFfmpeg = (Get-Content app/build/media-deps/ffmpeg-probe-receipt.json -Raw | ConvertFrom-Json).prefix
& $probePython app/prototypes/media-engine-probe/prepare.py --compiler-bin E:/Qt/Tools/mingw1310_64/bin --ninja E:/Qt/Tools/Ninja/ninja.exe --cmake 'E:/Program Files/CMake/bin/cmake.exe' --ffmpeg-prefix $probeFfmpeg --plus
& $probePython app/prototypes/media-engine-probe/make-fixtures.py --ffmpeg "$probeFfmpeg/bin/ffmpeg.exe"
& $probePython app/prototypes/media-engine-probe/make-quad-fixtures.py --ffmpeg "$probeFfmpeg/bin/ffmpeg.exe"
& $probePython app/prototypes/media-engine-probe/prepare-proxy-catalog.py --ffmpeg "$probeFfmpeg/bin/ffmpeg.exe"
& $probePython app/prototypes/media-engine-probe/make-color-fixtures.py --ffmpeg "$probeFfmpeg/bin/ffmpeg.exe"
# GES/MLT 导出检查共用同一组帧号资料；此生成脚本只需要既有 FFmpeg，不需要 GES SDK。
& $probePython app/prototypes/ges-engine-probe/make-fixtures.py --ffmpeg "$probeFfmpeg/bin/ffmpeg.exe"
$probeMlt = (Resolve-Path app/build/media-mlt-plus).Path
cmake -S app/prototypes/media-engine-probe -B app/build/media-engine-avformat-probe -G Ninja -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64 "-DMLT_BUILD=$probeMlt" "-DFFMPEG_PREFIX=$probeFfmpeg" -DPROBE_PLUS=ON -DPROBE_SCREEN=ON -DPROBE_EXPORT=ON "-DPython3_EXECUTABLE=$probePython"
cmake --build app/build/media-engine-avformat-probe --parallel 4
ctest --test-dir app/build/media-engine-avformat-probe -V --output-on-failure

# 原生 Windows 窗口验证会短时置顶并自动关闭，只操作原创测试素材且设备静音。
# 先前 OpenGL 有有限通过证据；默认 D3D11 当前失败，命令应如实返回非零。
& $probePython app/prototypes/media-engine-probe/check-screen.py --qt-bin E:/Qt/6.11.2/mingw_64/bin --ffmpeg-prefix $probeFfmpeg --variant opengl
& $probePython app/prototypes/media-engine-probe/check-screen.py --qt-bin E:/Qt/6.11.2/mingw_64/bin --ffmpeg-prefix $probeFfmpeg --variant default

# 仅原型关闭垂直同步，保持 D3D11；长检查约 80 秒，各次顺序运行。
& $probePython app/prototypes/media-engine-probe/check-screen.py --qt-bin E:/Qt/6.11.2/mingw_64/bin --ffmpeg-prefix $probeFfmpeg --variant no-vsync --long
& $probePython app/prototypes/media-engine-probe/check-screen.py --qt-bin E:/Qt/6.11.2/mingw_64/bin --ffmpeg-prefix $probeFfmpeg --variant no-vsync --quad original --long
& $probePython app/prototypes/media-engine-probe/check-screen.py --qt-bin E:/Qt/6.11.2/mingw_64/bin --ffmpeg-prefix $probeFfmpeg --variant no-vsync --quad proxy --long
```

两个测试配置均会保留原生 `clock` 诊断失败并返回非零；实际文件配置另保留未知矩阵码值保真诊断失败，导出组还保留默认 loader 十位彩色精度失败，不可把退出码改成成功后报告全通过。core 不运行真实文件/设备检查；含 avformat/plus 的媒体检查为 18 项（含三项色彩，启用导出时另加 5 项），`PROBE_SCREEN=ON` 再增加七项：三种帧率、64 秒序列、队列边界、四路原件和四路代理，共 30 项。四路项仅在 `PROBE_PLUS=ON` 时注册，需要 affine 与新增样例。只需 avformat 时去掉 `--plus`、改用 `media-mlt-avformat` 并显式设置 `-DPROBE_PLUS=OFF`，不要让旧缓存暗中保留检查；此时屏幕组保留五项。设备与 GUI 项串行执行，需实际可用的 Windows 默认输出设备，缺失会失败。屏幕目标还需现有 Qt Gui/Quick/QuickControls2/Test 和 Windows 中文字体，未通过安装新软件补齐依赖。

## 验证范围和日志

数据样例为四个 640×360、25 fps、75 帧 FFV1 文件及其 H.264 版本、两条一秒及两条 460 秒的 48 kHz 双声道 s16le 正弦 WAV；中文与空格文件路径实际进入视频解码器。H.264 为有损编码，以独立 FFmpeg 顺序解码后的实际像素作为参考；FFV1 按生成公式比较。文件清单、生成命令和 SHA-256 在 `app/build/media-engine-avformat-probe/fixtures/manifest.json`，已有未知/改动文件拒绝覆盖。

core `composite` 已被上游标为弃用，目前新增 plus `affine` 的独立对照；四路测试仍只离线拉帧，不验证 QML 显示或四路实时性能。RGBA 参考明确采用与固定 MLT 相同的 `neighbor+accurate_rnd+full_chroma_int` 转换参数，RGB 容差 ±1、alpha 精确。该组 8 位灰度样例不能当作完整 709/HDR 处理证明。

设备测试另生成六个 90 帧 FFV1 文件，帧率为 24000/1001、30000/1001、60000/1001；八个灰阶区域编码源身份和帧号。实际播放两条裁剪镜头及三帧空白，由设备采样位置选择并核对画面；不显示窗口、不输出非静音测试声。每种帧率六个会话覆盖暂停/继续、向前定位、向后定位后暂停取消、读取失败、呈现失败和恢复播放；两个音频源逐采样校验后才静音送入设备。此处仅验证短序列，约 20 ms 的设备回调允许跳过视频帧，不代表每帧屏幕呈现或长期稳定性。原型时钟限定 1–240 fps、8–192 kHz、24 小时；设备场景只测 48 kHz，尚未进入产品时间线。

日志位于 `app/build/`：

- `rfc005-media-engine-dependencies-first-20261206.txt`：core/包装/模块构建，上游 dlfcn 2/2。
- `rfc005-media-engine-core-first-20261206.txt`：3/5，空白画面假设和原生采样诊断失败；`core-second` 为 4/5。
- `rfc005-media-engine-avformat-first-20261206.txt`：6/7，新增实际 FFV1 通过，保留原生 clock 失败。
- `rfc005-media-engine-avformat-second-20261206.txt`：6/10，包含 H.264 有损参考错误、WAV 直接 avformat 缺少归一化导致崩溃。对应调试记录为 `rfc005-media-engine-audio-crash-20261206.txt`；调试器下表现为格式拒绝而非稳定崩溃。
- `rfc005-media-engine-avformat-third-20261206.txt`：9/10，改用 loader 与独立有损参考后通过，clock 仍失败。
- `rfc005-media-engine-avformat-build-final-20261206.txt`、`rfc005-media-engine-avformat-final-20261206.txt`：增加有理数时钟后构建通过，**10/11**、2.14 秒。
- `rfc005-media-engine-file-audio-repeat-20261206.txt`：针对先前崩溃，实际 WAV 专项连续十次通过，1.06 秒。
- `rfc005-media-engine-ffmpeg-verify-final-20261206.txt`、`rfc005-media-engine-repro-20261206.txt`：归档/展开文件及源码复核、再次配置/构建通过，无需重编媒体库。
- `rfc005-media-engine-rational-build-first-20261206.txt`：标准 C++ 回调转换编译失败；改为每帧预填充 PCM 后 `rational-build-second` 构建通过。
- `rfc005-media-engine-rational-wave-first-20261206.txt`、`rfc005-media-engine-rational-wave-diagnostic-20261206.txt`：59.94 fps 超过默认 producer out 点后采样不符；设置完整 in/out 后 `rational-all-final` 为 11/12。此时第二轨仍延后五帧。
- `rfc005-media-engine-rational-wave-phase-20261206.txt`：第二轨改为三帧非整周期起点，三种帧率各 13 个定位、实际混音 PCM 零误差、取消结果可识别，1/1。
- `rfc005-media-engine-final-review-build-20261206.txt`、`rfc005-media-engine-final-review-20261206.txt`：上一轮构建与全套原型，**11/12**、2.05 秒；`rfc005-media-engine-core-final-20261206.txt` 为不带文件后端的 **5/6**、0.45 秒。两者仍只失败于原生 clock 诊断。

- `rfc005-media-engine-plus-dependencies-first-20261206.txt`：core/avformat/plus 构建成功；`plus-first/second/third/diagnostic` 保留原型输出格式与参考转换错误，`plus-accurate` 为 **2/2**、1.87 秒。
- `rfc005-media-device-build-first-20261206.txt`：设备原型首次构建通过；`media-device-first` 为时钟通过、画面精确色度假设失败，`device-diagnostic` 记录实际分量。
- `rfc005-media-device-markers-first-20261206.txt`：改用帧号标记及既有逐分量 ±1 规则，三种帧率、18 个实际设备会话通过，**1/1**、15.00 秒。
- `rfc005-media-device-all-first-20261206.txt`：上一轮设备/affine 全套 **14/15**、18.54 秒，仍仅失败于原生 clock 诊断。
- `rfc005-media-device-core-build-20261206.txt`、`rfc005-media-device-core-clock-20261206.txt`：无 FFmpeg/Qt/设备依赖的 core 配置重新构建通过，新增的有理数反查专项 **1/1**、0.36 秒；未重复其他不受影响的 core 项。
- `rfc005-media-screen-build-first-20261206.txt`、`screen-build-second`、`screen-result-build`：GUI 原型及结果登记构建；配置时 Qt 的可选 Vulkan/TaskTree 依赖提示保留，没有因此安装组件。
- `rfc005-media-screen-first-20261206.txt`：首轮 29.97 fps 逻辑通过，但截图缺中文，失败画面保留为 `rfc005-media-screen-missing-glyphs-20261206.png`。进程内加载现有字体后 `rfc005-media-screen-offscreen-20261206.txt` 为 **3/3**、34.26 秒。
- `rfc005-media-screen-all-final-20261206.txt`：补充截图前重绘、提前退出拒绝和新 runId 结果记录后，最新全套 **17/18**、51.55 秒；三项软件 GUI 通过，原生 clock 诊断继续失败。

原生 Windows 比较由 `check-screen.py` 独立运行，不包括在上述 18 项中。`--variant` 支持 default、software、opengl、warp、no-vblank、no-flip、basic-no-vblank，各次只改变子进程变量。默认/basic/no-flip 的 D3D11 路径正常播放区间没有重绘，明确失败；软件有 99 次重绘，OpenGL 有 71 次，WARP/vblank 配置仅 12–14 次。功能活动性测试至少五次重绘仅用于排除画面完全不更新，不代表流畅度通过；序列总共 128 帧，所有路径仍受现有取帧/呈现节奏限制。

Windows 日志及截图/`result.json` 位于构建目录的 `screen-windows-<variant>-<rate>.log` 与同名目录。`result.json` 每次先写 running，再更新 passed/failed；异常退出不能留下旧的成功记录，脚本还检查 runId 确实变化。最终 OpenGL 日志确认 Radeon RX550/550、OpenGL 4.6；默认 D3D11 的根因仍未确定，完整配置表和早期诊断日志见 DEV-009 第 3.2 节。离屏截图位于 `screen-24000/30000/60000`，每组六张，核对暂停/正向/空白/反向/停止/结束；本轮 devicePixelRatio=1，不作为 Narrator 或 Windows 150% 人工验收。

2026-12-06 的呈现原型没有修改产品源码。2026-12-07 又为共享设备接口增加可选查询间隔，产品目标重建及六项定向回归已通过；schema v34 不变。原型里的暂停、定位、代理回切和多镜头窗口不代表产品已有对应入口。尚未通过的专业门槛见 DEV-009；本原型不能关闭 RFC-005 的 007/009/010 或 RFC-006/007。

## 2026-12-07 调度与四路验证补充

视频解码在专用线程进行，最多八张 640×360 RGBA；设备回调使用 4 ms 等待间隔，GUI 邮箱只保留最新画面。慢解码允许使用最近且不晚于设备时刻的帧，返回真实帧号；不把它标成目标帧。暂停同时等待设备与画面就绪，设备结束后最多等 1500 ms 补齐末帧，单独统计末帧等待和音频结束前发布数。原件/代理每个象限均核对十区来源/帧号标记；这些简单素材不是复杂真实项目的性能证明。

队列、四路原件/代理专项 `rfc005-screen-quad-latest-20261207.txt` 为 **3/3**、31.85 秒。原件短段发布/绘制 61/128 帧、补末帧等 28 ms，代理发布/绘制 128/128；功能通过不等于原件帧率达标。首次原件的末帧失败保存在 `rfc005-screen-quad-first-20261207.txt`；只补末帧等待而尚未修正旧帧丢弃的结果保存在 `rfc005-screen-quad-tail-20261207.txt`，不可将这些旧结果当作最终代码表现。

原生窗口脚本新增 `--variant no-vsync`（只设子进程 `QSG_NO_VSYNC=1`）、`--long` 和 `--quad original|proxy`；各组合保留独立日志目录。默认 D3D11 的队列对照仍失败，日志 `rfc005-screen-queue-d3d-baseline-20261207.txt`；显式请求更新的无效诊断为 `rfc005-screen-window-update-diagnostic-20261207.txt`，对应代码已撤销。

最终 `rfc005-screen-remaining-final-20261207.txt` 为 **18/19**、123.77 秒，与专项合计 **21/22**；原生精确采样诊断失败保留。软件长段 3840 帧发布 3838、实际绘制 3837，设备准确播放 3,075,072 个采样帧。随后串行运行的 Windows 四路长段，原件发布 1556、绘制 1546、末帧等 46 ms，代理发布/绘制均 3840、末帧无等待；原件仍不足 59.94 fps。完整计数/限制见 DEV-009 第 3.3 节，日志为构建目录下 `screen-windows-no-vsync-quad-original-long-60000.log` 与 `screen-windows-no-vsync-quad-proxy-long-60000.log`。

产品 `rfc005-screen-queue-product-final-20261207.txt` **6/6**、49.05 秒单独计数。此前 product-regression 与构建存在重叠；`screen-queue-regression` 和单路原生长段可能重叠，均保留但不用作最终证据。最新上述组按顺序执行，没有同时开启设备测试。

随后新增的色彩输入组 `rfc005-media-color-diagnostic-20261207.txt` 为 **1/2**、0.35 秒，累计分组覆盖 **24 项、22 项通过**。已标明 SDR/PQ/HLG 的 10 位灰阶/传递特性保留，有限 SDR 灰阶可转 RGBA；不表示 HDR 显示通过。未知矩阵被推断为 601 后灰阶 128→124，独立保真断言继续真实失败，未放宽容差。初版资料缺少实际传递标签、修复资料生成方式及详细边界见 DEV-009 第 3.4 节；未知素材的默认矩阵不能冒充原始声明。

显式输入解释检查 `color_override` 已加入：先依据独立 ffprobe 记录及文件摘要确认源的矩阵/传递特性未知、范围有限，再明确设置 `force_colorspace=709` 和 `force_full_range=0`。八条 10 位 Y/U/V 原码值精确保持，传递特性仍为未知 2，源文件摘要不变。它证明可显式解释这组输入，不自动把未知源视为 Rec.709，也不证明显示正确。

最新色彩组 `rfc005-color-override-first-20261207.txt` **2/3**、0.56 秒；与此前 21/22 合计覆盖 **25 项、23 项通过**；另有导出恢复专项 **1/1**，总计 **26 项、24 项通过**。原生采样和未设解释的未知色彩诊断仍失败。只新增独立原型检查/分派，产品源码与屏幕逻辑未变，因此未重复此前已通过的设备长播放或产品全量回归。

导出专项 `rfc005-export-probe-final-20261207.txt` **1/1**、0.63 秒：MLT 真实编码后取消、真实缺失父目录失败、预先存在输出拒绝覆盖，随后成功重试。原型先写唯一目录的 `.partial.mkv`，独立 ffprobe 验证 40 帧/25 fps/逐帧 PTS，FFmpeg 解码与源逐区比较最大 YUV 误差 0，再改名为测试成品。原件/旧输出摘要不变，取消的已知暂存已删除，失败日志与本次 result.json 保留。`PROBE_EXPORT` 默认关闭；启用需 Python 和共用的八区帧号资料。此范围不覆盖产品导出、音频/字幕/效果组合或进程崩溃后的任务恢复。


音画导出新增 `MediaEngine_export_audio_recovery`；`PROBE_EXPORT=ON` 同时注册纯视频与音画检查，均串行。可复现：

```powershell
& 'E:/Program Files/CMake/bin/ctest.exe' --test-dir app/build/media-engine-avformat-probe -R '^MediaEngine_(export_.*|rational_wave|device_playback)$' -j 1 -V
```

需已有 `fixtures/dialogue.wav`、`music.wav` 与八区帧号资料。导出比较代码使用独立 WAV 整数样本，不复用 C++ 混合函数；40 帧/25 fps，双声道 48 kHz 共 76,800 采样帧，含音乐延迟、空白画面和静音尾段。视频仍按源身份/帧号/逐帧 PTS 核对，PCM 逐样本零误差；包 PTS 允许 Matroska 毫秒时间基的半单位舍入。测试环境禁止 Python 字节码缓存。

首次声音在空白画面处被按错误格式读取；`rfc005-export-audio-first-20261207.txt` 与顶层转换无效的 `rfc005-export-audio-conversion-20261207.txt` 保留。最终背景改由 loader 创建，画面状态复制后仍有音频转换回调，未修改上游。新增第十个声音帧之后真实打开缺失路径的检查，来源首错锁定、暂存不发布，重试新建来源；不删除原始文件。

`rfc005-export-audio-source-final-20261207.txt` **4/4**、16.65 秒（有理数 PCM、设备播放、两种导出），MLT 分组累计 **25/27**，仍有原生时钟和默认未知色彩两项失败。音画证据目录 `export-probe-z8kxq5xf`；取消、来源失败、目的地失败和后续成功结果有独立记录，原件与旧输出摘要不变。该组不覆盖分数帧率成品、复杂效果或产品持久任务恢复。


分数帧率导出新增 `MediaEngine_export_fractional`，同属 `PROBE_EXPORT=ON`。需既有 `dialogue-460s.wav`、`music-460s.wav` 和 `clock-markers-{24000,30000,60000}-{0,1}.mkv`；无需新增素材或软件。专项：

```powershell
& 'E:/Program Files/CMake/bin/ctest.exe' --test-dir app/build/media-engine-avformat-probe -R '^MediaEngine_export_' -j 1 -V
```

三个场景从帧 9180/13445/26899 开始，各 73 帧（29 + 四帧空白 + 40），分别是 24000/1001、30000/1001、60000/1001。输出从零计时，声音保留绝对采样相位，原 WAV 整数求和参考与引擎实现独立。连续有理数静音底轨防止全空音轨回退到浮点边界；背景需覆盖远端位置。首轮误要求 Matroska 精确平均帧率、随后背景范围和少一采样的失败日志均在 `rfc005-fractional-export-{first,phase,background}-20261207.txt`。

验证器直接读取 Matroska DefaultDuration（整数纳秒精度）并分别核对探测周期、每帧 PTS 和每包采样时间；错误目标帧率/探测帧率、篡改时长与截断副本必须拒绝。原文件不变，不允许用放宽 PCM 误差来掩盖边界丢样。

最终 `rfc005-fractional-export-final-20261207.txt` **3/3**、3.69 秒，三种输出采样帧分别 146,146 / 116,917 / 58,459，误差 0，结果目录 `fractional-export-q98aa6by`。MLT 分组累计 **26/28**，两项既有诊断仍失败；本组只是较远位置的短范围，不覆盖连续长成片或最终格式/效果/产品持久恢复。产品源码与 schema v34 未变。

## 2026-12-07 彩色十位输出补充

`PROBE_EXPORT=ON` 新增 `MediaEngine_export_color` 和 `MediaEngine_export_color_default`。前者先完整检查源为逐行扫描，再仅移除 loader 自带的旧 `avdeinterlace`；后者保留默认加载链，**应如实返回失败**。不设置 `WILL_FAIL` 或放宽容差。专项可复现：

```powershell
& 'E:/Program Files/CMake/bin/ctest.exe' --test-dir app/build/media-engine-avformat-probe -R '^MediaEngine_export_color(_default)?$' -j 1 -V
```

每次自行在新的 `color-export-*` 目录制作 SDR/PQ/HLG 各两个 18 帧的 640×360、25 fps FFV1，中文/空格路径进入引擎；两次裁剪输出 14 帧。素材的非零低位和上下色度变化能够暴露灰阶检查未覆盖的降位深问题。原始输入与最终输出均由独立 FFmpeg 完整解码，按整数公式逐样本核验；流及每帧的位深、范围、矩阵、原色、传递特性和 PTS 同时核对。源/playlist/tractor 首帧快照另留摘要。

默认路径的三个样例均出现 Y/U/V 最大误差 3/255/240。原因及源码见 DEV-009 第 3.8 节；仅给消费端指定十位格式不能消除 loader 的八位中间步骤。限定逐行适配后三组全采样误差零；真实八位输出、错误传递标签、降八位再升十位、错误帧顺序和实际隔行源五种反例均拒绝。失败与成功路径原件 SHA 不变；只有验证通过的暂存改名为测试成品。

构建 `rfc005-color-export-build-final-20261207.txt` 成功；完整导出组 `rfc005-color-export-final-20261207.txt` **4/5**、19.02 秒。最后补强来源复核的彩色专项 `rfc005-color-export-source-final-20261207.txt` **1/2**、15.00 秒；适配 10.10 秒通过，默认链 4.89 秒失败。对应 `color-export-05h2krim` 与 `color-export-t8s_0c63` 的结果 JSON 含实际命令、源摘要、输出/反例验证。失败保留，MLT 分组累计 **27/30**，不是本轮全套重跑。

这只验证同色彩解释的逐行无损裁剪，不验证 HDR 显示、色调映射、混合色彩、mastering 元数据、复杂效果、空间变换或发布编码。没有修改产品主构建/代码/schema v35，没有新增依赖或系统安装。

## 2026-12-07 Windows 更新通知与单窗口呈现

`PROBE_SCREEN=ON` 增加 `SceneForgeDxgiProbe`。使用现有 Windows DXGI 和 Qt Core，无新增安装；通过脚本运行以限定整个系统测量最多 20 秒：

```powershell
& $probePython app/prototypes/media-engine-probe/check-dxgi.py --qt-bin E:/Qt/6.11.2/mingw_64/bin
& $probePython app/prototypes/media-engine-probe/check-screen.py --qt-bin E:/Qt/6.11.2/mingw_64/bin --ffmpeg-prefix $probeFfmpeg --variant window-timer --require-all-frames --trace
```

`check-screen.py` 现为每次运行分配唯一目录 `screen-windows-<配置>-<帧率>-<随机标识>`，日志是同名 `.log`；早期不带随机标识的记录仍保留。`--trace` 仅设置子进程的 Qt 更新/渲染分类日志，`--require-all-frames` 使未完整绘制的本次样例明确失败。超时会保存输出并返回非零。`window-timer` 通过原型自己的开关调用单窗口 `QSurfaceFormat::setSwapInterval(0)`，不设置全局 `QSG_NO_VSYNC` 或 `QT_D3D_*`；`timer-updates` 仅用于对照绕过同步通知及帧延迟等待对象后的行为。

当前活动输出 32 次 `WaitForVBlank` 均 S_OK、1.7–7.8 微秒，Qt 同步线程因不超过一毫秒而没有发送更新通知。结果为 `dxgi-waits-77l435aj/result.json`，对应有界运行回执和 `rfc005-dxgi-waits-verified-20261207.txt`。这定位到当前系统信号和 Qt 路径，不等于确定物理显示器/驱动根因。同步呈现对照日志的 swap 阶段中位数为 168 ms；单窗口零间隔对照中位数为 0、最大 2 ms，详见 DEV-009 第 3.9 节。

新单窗口模式的三帧率短段全部进入绘制回调，56/56、68/68、128/128；四路代理长段 3839/3840，严格检查失败。默认模式 0/128、仅绕过通知/等待对象 13/128 均保留失败。日志为 `rfc005-window-presentation-{24000,30000,first,proxy-long,default-final,timer-negative}-20261207.txt`。原有离屏软件回归 **3/3**、32.68 秒，日志 `rfc005-window-presentation-software-regression-20261207.txt`；窗口与音频设备场景均串行运行。

全部绘制是附加诊断，不能等同于物理屏幕每帧显示、无撕裂或声音/画面物理延迟。没有修改产品主程序或渲染策略，MLT CTest 数仍为 30，原生 Windows 对照及 DXGI 测量单独计数；媒体引擎选择及实际序列仍待后续工作。

## 2026-12-07 持久代理身份与来源失效

四路预览现在要求先运行上述 `prepare-proxy-catalog.py`，生成 `fixtures/quad-proxy-catalog.json`。登记器核对四对自产原件/代理的全部 720 帧来源条纹、CFR 时间和逐行属性，不能用于任意自然素材代理。已有清单相同时保持字节及身份不变，不同则保留并拒绝覆盖；Qt 消费端限定四路、90 帧、60000/1001、每文件 64 MiB、清单 256 KiB 及同目录普通文件。

每次定位/回切沿用启动时的来源快照，核验清单和文件后复制到独立临时目录，引擎只读已核验副本，结束再核对原件。代理损坏/缺失明确失败，旧画面清除；可以显式选用原件，恢复正确代理后仍回到原检查帧。代理模式暂不支持原件离线，异常进程退出的副本回收尚未进入产品策略。

复现新增检查及相关回归：

```powershell
& 'E:/Program Files/CMake/bin/ctest.exe' --test-dir app/build/media-engine-avformat-probe -R '^(MediaProxy_registration|MediaScreen_(proxy_identity|queue|quad|proxy|24000|30000|60000))$' -j 1 --output-on-failure
& $probePython app/prototypes/media-engine-probe/check-screen.py --qt-bin E:/Qt/6.11.2/mingw_64/bin --ffmpeg-prefix $probeFfmpeg --variant window-timer --quad proxy
```

核心/四路为 **4/4**、71.27 秒（`rfc005-proxy-identity-core-final-20261207.txt`），独立登记/三帧率为 **4/4**、34.12 秒（`rfc005-proxy-identity-regression-final-20261207.txt`）。验证器用错来源、平移一帧、改变帧率、时间间隙四种实际反例；同时验证已有不同清单不可覆盖。`proxy-catalog-evidence-tf6q5etd/result.json` 保留命令、拒绝原因和源摘要。文件和清单篡改、缺失、恢复、播放结束撤回成功、控制器清屏及同帧恢复、取消及临时副本清理见核心明细日志。

Windows 四路代理短段结果 `screen-windows-window-timer-quad-proxy-60000-ihmxyn5l/result.json` 包含本次来源 UUID/修订/摘要，128 帧全部解码/发布/绘制，102,502 个设备采样帧；八张截图及关闭释放通过。新增两项后分组累计 **29/32**，不是全套重跑。原生采样/未知色彩/默认十位链诊断、默认 Windows 渲染与较长序列的已有问题没有被关闭。

实际样例的原色/传递特性标签缺失，清单记录未知；不能把请求编码参数当成成功写入标签，也不能把本组身份/时间验证当作色彩验收。产品主程序、作品资产模型及 schema v35 未改，代理产品化和实际剪辑序列仍待后续实施。

## 2026-12-07 效果与运动分析

`PROBE_PLUS=ON` 增加独立效果目标和 `MediaEffect_mask/motion/stabilize`。前两项比较复杂动态 alpha、局部修正、关键帧/插值/旋转与栅格标题的实际像素；`stabilize` 是保留失败的原生 deshake 质量/重复定位诊断。样例为自产 320×180、31 帧、25 fps，无需外部素材。Python 使用本机已有 NumPy/Pillow；验证不用可被 `python -O` 关闭的断言。

另可启用固定 OpenCV 4.12.0 的 KCF 及相位相关分析；不是 MLT `opencv.tracker` 模块。分析先保存，渲染时校验源 SHA 和完整帧表；失效不显示旧跟踪标记，手工修正另存。仅验证固定尺寸跟踪与 ±16 像素平移稳定；不代表通用相机运动、自然素材或高位深质量。

```powershell
$probePython = 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'
& $probePython app/prototypes/media-engine-probe/prepare-opencv.py --compiler-bin E:/Qt/Tools/mingw1310_64/bin --ninja E:/Qt/Tools/Ninja/ninja.exe --cmake 'E:/Program Files/CMake/bin/cmake.exe'
& 'E:/Program Files/CMake/bin/cmake.exe' -S app/prototypes/media-engine-probe -B app/build/media-engine-avformat-probe -DPROBE_OPENCV=ON -DOpenCV_DIR=D:/MyCode/SceneForge/app/build/media-opencv/stage/x64/mingw/lib
& 'E:/Program Files/CMake/bin/cmake.exe' --build app/build/media-engine-avformat-probe --target SceneForgeMediaEffectProbe --parallel 4
& 'E:/Program Files/CMake/bin/ctest.exe' --test-dir app/build/media-engine-avformat-probe -R '^(MediaEffect_.*|MediaEngine_(keyframes|affine|h264_affine))$' -j 1 -V
```

以上是在既有 avformat/plus 配置上增配；依赖与样例均留在 `app/build/`，不修改系统环境变量或安装目录。固定 OpenCV 提交 `49486f61fb25722cbcf586b7f4320921d46fb38e`，归档 SHA `8f00b42869ab2836be36090f6631ae4c38ba59171e22a69a8e0f92f8ef1771d4`；contrib 提交 `d943e1d61c8bc556a13783e1546ee7c1a9e0b1cf`，归档 SHA `79b55fa0d0edc6b2766f20cc97baf9dcee5f974870d5afeb1f8e3c623623b59b`。实际 core/imgproc/plot/video/tracking 模块、构建命令及源校验结果记录在 `media-opencv/sceneforge-build-receipt.json`，Apache-2.0 与历史 BSD 文件许可分别保留。

相关最终回归 **7/8**、12.83 秒，原生稳定诊断继续失败；套件累计 **33/37**，并非全套重跑。每个场景独立目录保存 `result.json`、来源、分析/修正文件、实际 RGBA、命令日志及截图；全部来源结束 SHA 复核。完整结果和限制见 DEV-009 第 3.11 节。产品效果编辑器、实际序列、完整色彩/显示/输出组合仍未交付。

最终脚本还关闭不需要的 G-API/ADE、Protobuf、LAPACK 和图片编解码配置；原始构建日志和缓存保留。依赖精简后再验效果组 **4/5**、11.44 秒（`rfc005-effects-minimal-20261207.txt`），保留同一原生稳定失败。实际程序/DLL 的 SHA 与导入库保存在 `rfc005-effects-runtime-20261207.json`；成功路径截图与之前已查看版本完全相同。具体最终目录见 DEV-009 第 3.11 节。


## 2026-12-07 显式显示转换与混合

`colordisplaytransform.*` 负责进程内 libavfilter 转换，`colordisplaysource.*` 负责原始标签/逐帧检查及 MLT 来源，`colordisplaymain.cpp` 负责裁剪/合成与完整结果输出；`colordisplayfixtures.py` 和 `check-color-display.py` 负责自产素材、独立数学参考/管线对照和反例。`colordisplayscreen.cpp`、`check-color-window.py` 只将已核验帧送入 Windows Qt Quick 并核对实际绘制。

范围限定为 320×180、25 fps、12 帧、有限范围十位逐行 FFV1。SDR 按显示端 BT.1886，PQ/HLG 经浮点 RGB、明确 1000 nit 峰值/100 nit 参考与 Reinhard 后转为 sRGB RGBA64；混合在编码 sRGB 中完成，不声称线性光/HDR mastering。未知标签、隔行头和中途隔行明确拒绝。所有帧先成功再创建有界原型结果，不代表产品持久任务或输入副本机制。

```powershell
& 'E:/Program Files/CMake/bin/cmake.exe' --build app/build/media-engine-avformat-probe --target SceneForgeColorDisplayProbe SceneForgeColorDisplayScreen --parallel 4
& 'E:/Program Files/CMake/bin/ctest.exe' --test-dir app/build/media-engine-avformat-probe -R '^MediaColorDisplay_' -j 1 -V
# 将 --source 替换成本次 passed mixed 检查返回的唯一证据目录；两种缩放顺序执行。
& $probePython app/prototypes/media-engine-probe/check-color-window.py --source app/build/media-engine-avformat-probe/color-display-mixed-8c_s4bxl --build app/build/media-engine-avformat-probe --qt-bin E:/Qt/6.11.2/mingw_64/bin --mlt-build app/build/media-mlt-plus --scale 1
& $probePython app/prototypes/media-engine-probe/check-color-window.py --source app/build/media-engine-avformat-probe/color-display-mixed-8c_s4bxl --build app/build/media-engine-avformat-probe --qt-bin E:/Qt/6.11.2/mingw_64/bin --mlt-build app/build/media-mlt-plus --scale 1.5
```

最终相关回归 8/8，两种缩放各 60 帧/15 张截图、色块零差；日志、数学误差和失败修复见 [DEV-009 第 3.12 节](../../../docs/development/media-engine-evaluation.md)。累计 37/41 属分组证据，四项原有诊断失败未关闭。原生 HDR 显示、自动峰值、实时高分辨率组合及完整产品接入仍待实现。


## 2026-12-07 压缩声音与源采样裁剪

`compressedaudiodecode.*` 只负责有界顺序解码和完整浮点 WAV 发布，`compressedaudiomain.cpp` 组装双轨裁剪/混音原型，`check-compressed-audio.py` 创建原创 MP3/M4A/ADTS、独立执行参考解码、验证采样和失败语义。`rationalwaveproducer.*` 支持经校验的双声道 48 kHz PCM 及独立源采样入点；不改产品解码器。

```powershell
& 'E:/Program Files/CMake/bin/cmake.exe' --build app/build/media-engine-avformat-probe --target SceneForgeCompressedAudioProbe SceneForgeMediaEngineProbe SceneForgeMediaScreenProbe --parallel 4
& 'E:/Program Files/CMake/bin/ctest.exe' --test-dir app/build/media-engine-avformat-probe -R '^(MediaCompressedAudio_.*|MediaEngine_(rational_wave|device_playback|export_audio_recovery|export_fractional)|MediaScreen_(30000|queue))$' -j 1 -V
```

最终相关 9/9、39.31 秒；新三项使累计变为 40/44，四项旧诊断保持失败。13 秒原创样例、三种分数帧率、浮点保真、实际取消/目标冲突、时间间隙及 ADTS 中途格式变化均有证据；AAC 填充导致解码采样数大于原始创作时长，不能自行推断无缝终点。详细数值、日志和产品接入边界见 [DEV-009 第 3.13 节](../../../docs/development/media-engine-evaluation.md)。


## 2026-12-07 最小运行目录与资源检查

`processmetrics.*` 封装只读 Windows 进程资源/模块查询，`runtimemain.cpp` 重复验证已有真实文件图和混音后记录生命周期，`check-runtime-bundle.py` 递归固定依赖并在新目录/隔离 PATH 中验证。只评估 Qt Core/MLT core、avformat、plus/FFmpeg，不含完整 Qt Quick/OpenCV 产品包。

```powershell
& 'E:/Program Files/CMake/bin/cmake.exe' --build app/build/media-engine-avformat-probe --target SceneForgeRuntimeProbe --parallel 4
# evidence 参数必须指向已通过相应检查的目录；脚本验证其收据与输出摘要。
& $probePython app/prototypes/media-engine-probe/check-runtime-bundle.py --build app/build/media-engine-avformat-probe --mlt-build app/build/media-mlt-plus --ffmpeg-prefix app/build/media-deps/ffmpeg-855357352/ffmpeg-n8.1.4-6-gb017be31ff-win64-lgpl-shared-8.1 --qt-bin E:/Qt/6.11.2/mingw_64/bin --toolchain-bin E:/Qt/Tools/mingw1310_64/bin --color-evidence app/build/media-engine-avformat-probe/color-display-mixed-8c_s4bxl --audio-evidence app/build/media-engine-avformat-probe/compressed-audio-mp3-l_l8ceyz --bounded-workers
```

不传 `--bounded-workers` 可复现上游默认线程配置对照，已有一次资源增量失败。限定子进程解码 2/切片 4 后通过原上限；缺模块失败/恢复、像素/声音一致及实际模块位置通过，最终证据在 `runtime-bundle-yfmpm5dm`。本项不纳入 CTest 40/44 计数，不替代产品打包/许可证、干净机、长期泄漏或高分辨率容量验收，详见 [DEV-009 第 3.14 节](../../../docs/development/media-engine-evaluation.md)。
