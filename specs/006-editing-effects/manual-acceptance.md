---
title: RFC-006 实机人工验收步骤与记录
doc_id: MAN-R006
rfc_id: RFC-006
version: 0.5-draft
date_created: 2026-12-08
last_updated: 2026-12-17
status: in_progress
---

# RFC-006 实机人工验收步骤与记录

## 2026-12-17 当前审核入口

打开[恢复后的自然素材审核页](http://127.0.0.1:8765/)，仍审核相同的 576 帧和 12 段声音；当前生成包为 `app/build/external-media/natural-review-pack-20261217-r7/`。完成后分别点击“导出画面 CSV”“导出声音 CSV”和“下载进度备份”，文件会直接保存到 `review-data/rfc006/`。该目录不在构建输出内且不会提交到 Git，仍应另做备份。

本次发现并修复了旧页面的窗口排序／音画分组错误。旧画面进度按来源和坐标恢复，旧声音进度须重新试听填写，原浏览器记录保留；不要把旧分组下的声音判断直接当作本次通过。当前浏览器解码和脚本回归仅证明审核工具可用，尚无真人标签或视听结论。恢复步骤、重启命令和日志见[本次记录](recovery-20261217.md)及[工具说明](../../app/prototypes/rfc006-natural-media-review/README.md#recovery-after-local-build-output-is-removed)。下方旧 R6 路径保留为历史信息，当前接收目录以上述路径为准。

此模板用于补充任务级自动化证据，不预填“通过”。每次运行应复制记录区，写入应用版本／Git 修订、Windows 版本、显示缩放、显示器／音频设备、源素材身份和结果。具体未决外部条件见 [外部条件清单](external-acceptance.md)。不得用开发者主机的截图覆盖失败记录。

## 2026-12-14 主机状态复查（非人工验收）

两台连接显示器为 1920×1080、有效 DPI 96（100%）；Narrator 未运行；声音设备枚举为 Realtek High Definition Audio 与 AMD High Definition Audio Device，未播放或试听。自然素材 R6 页面在本机 loopback 返回 HTTP 200，但审核包 `reviews/` 目录没有审核人导出。主机报告 hypervisor 存在，但没有可用 Sandbox／虚拟机管理器被找到，未启动干净系统。原始采集记录：`app/build/external-media/rfc006-windows-and-review-observation-20261214.json`。Windows 150%、Narrator 朗读、实际显示观感、物理听感与自然素材标签仍为“未执行”。

你已确认由你本人完成自然画面／声音审核并提供导出。当前复核页在 [http://127.0.0.1:8765/](http://127.0.0.1:8765/)；对应素材包为 `app/build/external-media/natural-review-pack-20261212-final-r6/`。完成后请从页面导出 576 帧画面 CSV、12 窗口声音 CSV 和进度 JSON；提交后将按 [R6 审计器说明](../../app/prototypes/rfc006-natural-media-review/README.md)核验文件来源、顺序和标签完整度。此前复核显示导出目录为空；样本以外的帧仍未知。

用户已确认由其本人完成自然画面与声音审核并提供 R6 导出；当前尚未收到审核文件。此前记录的 1214 条关闭期 TypeError 属于修复前暂存版本，后续使用同一烟测器对修复前后版本进行反向回归，结果分别复现 1214 条与 0 条；详细日志和摘要见[本机验收索引](local-acceptance.md)。该自动化只核验产品关闭生命周期，不代替任何人工操作、视听判断或设备签核。

2026-12-10 已有 Windows QPA 实体窗口、原生对话框和独立 UI Automation 自动化证据，并新增自然电影六秒正式导入／预览／成片独立解码及本机运行库暂存审计，详细结果和失败历史见 [任务台账](tasks.md)。这些记录用于减少重复准备；没有执行的物理听感、显示器观感、Windows 系统缩放切换、Narrator 朗读及干净机安装仍填写“未执行”。Qt scale 1／1.5 不能填作 Windows 系统缩放验收，静态依赖与隔离 CLI 成功不能填作干净机安装通过。

## 2026-12-11 原生系统缩放自动化补充记录（非人工签核）

| 字段 | 实测记录 |
|---|---|
| 日期与执行人 | 2026-12-11；本机自动化执行，未进行审核人签字 |
| 应用版本／Git 修订／构建日志 | 基础 HEAD `cc8e72dea125d7811d5d2fa037b9db95cd1cb693`；当前工作区含未提交的最小窗口 QML 测试修正；恢复构建 `app/build/rfc006-recovery-serial-20261211/ProjectUiTests.exe` |
| Windows 版本与设备 | Windows 11 家庭版，build 26100；`\\.\DISPLAY1` 与 `\\.\DISPLAY2` |
| 缩放（100%／150%）／Narrator 版本 | 两台屏幕当前有效 DPI 均为 96（原生 100%）；150% 未执行；Narrator 未运行 |
| 显示器型号／分辨率／HDR 校准状态 | 两台均为 1920×1080；型号／校准状态未记录 |
| 音频设备与输出格式 | 枚举 Realtek High Definition Audio、AMD High Definition Audio Device；未试听，未核验物理输出格式 |
| 素材摘要、技术属性、授权 | 两个实体窗口专项使用测试夹具；未用于自然素材质量评估 |
| 执行 AC／步骤 | Windows QPA、未设置 `QT_SCALE_FACTOR`：`SequenceEditorWorkflow` 20/20；`SequenceVideoEffectsWorkflow` 14/14。另在 Qt offscreen 完整 `ProjectUiTests` 465/465 |
| 结果（通过／失败／未执行）及复现步骤 | 当前原生 100% 下两项自动化通过。产品最小窗口 900×620 的键盘／焦点检查通过。完整人工 Windows 流程、系统 150%、Narrator 朗读、显示器观感、自然素材误报判断及耳机／扬声器试听未执行 |
| 截图／记录文件路径 | `app/build/rfc006-windows-native-system-100-minimum-window-20261211.txt`、`app/build/rfc006-windows-native-system-100-effects-20261211.txt`、`app/build/rfc006-project-ui-after-min-window-test-fix-20261211.txt`、`app/build/external-media/rfc006-windows-native-display-observation-20261211.json` |
| 已知问题、负责人、复测版本 | 当前显示器没有原生 150% 条件；需审核人执行自然画面／声音判断，并由发行负责人完成干净机与许可检查。任务仍开放 |

## 运行前

1. 使用已授权、可用于本次验收的 1080p 或更高分辨率 SDR 709 镜头、HLG/PQ 镜头、绿幕（含发丝／半透明或运动模糊边缘）、含明显位移的稳定镜头，以及对白／音乐／环境声样例。记录 SHA-256、实际尺寸、帧率、色彩信息和授权依据；不要将素材本体附加到应用日志。
2. 固定本次应用构建和媒体工作进程版本，保存支持矩阵。确认作品有独立备份，并将验收输入放在副本作品中。
3. 自动化和实机操作分开记录：CTest/QML 的通过数量写为自动化证据；物理显示、扬声器／耳机、Narrator 与主观画面质量写为人工证据。

## 工作流

### 编辑、时间线与历史

- 在副本序列上拆分、移动、拼接并执行涟漪／滚动／滑移／滑动操作；试听多轨和至少五路机位。确认声音与镜头切换同步，锁定轨道不动，版本差异和撤销／重做对应到实际内容。
- 在 23.976／29.97 DF／59.94 项目定位标记和边界。确认显示的时间码模式、帧号、入出点和序列播放位置一致。
- 分别从原件预览、代理预览和导出回看同一高分辨率镜头；核对输出清单使用原件摘要、原件和编辑版本没有改写。记录准备时间、掉帧、内存/GPU 和取消等待时间。

### 画面、色彩、效果与字幕

- 在已标记的 Rec.709 监视器查看 SDR、HLG/PQ 预览和实际输出。检查肤色、黑位、高光滚降、饱和度及字幕；比较波形图／直方图与画面变化。不要把 HDR 文件的标签当作 HDR 监视器显示证据。
- 对自然绿幕调节取色和边缘，逐帧查看头发、运动模糊、透明物与背景边缘；对稳定和跟踪分别检查跟踪丢失、重指定起点、手工修偏、作用范围结束和效果关闭。确认效果局部修正，不改变原片或其他效果。
- 对授权自然电影的 12 个分布式检查窗口，按 `app/prototypes/rfc006-natural-media-review/natural-finding-label-template.csv` 逐帧标注重复画面／运动模糊线索是否属实，并标记检测到但未提示的可核验问题；将人工标签与 `app/build/external-media/natural-audio-findings-distributed-20261211.txt` 中的规则及半开帧区间对照，记录误报、漏报、复核人和素材来源。`truth*` 标注现象是否存在，`editorialIntent` 与 `requiresCorrection` 分别判断是否有意和是否需修改。重复画面已另有全片原始解码帧摘要核验，记录于 `app/build/external-media/rfc006-natural-finding-density-source-hash-20261211.json`；仍需判断停帧是否符合剪辑意图。模板中空白真值表示尚未复核；未检查的影片帧不纳入通过结论。
- 复核自然声音时，`productAudioCueRules` 是产品报告半开帧区间的机器映射，空白不能视为不存在声音问题。使用 `app/build/external-media/tears_of_steel_48k_pcm24.wav`，按 CSV 的 `timeSeconds` 对齐试听，并对照同次序列预览的 `audioSignalAnalysis` 采样窗口及声道线索；参考测量与源 WAV 的独立比较见 `app/build/external-media/natural-audio-source-crosscheck-20261212.json`。固定 FFprobe 显示原 MOV 视频与 MP3 音轨都从 `start_pts=0` 开始，但音轨和提取 PCM 均比画面短约 73.6 ms；证据见 `app/build/external-media/natural-audio-sync-probe-20261212.json`。容器时间戳不证明实际口型／声学同步；审核人需单独标记已知偏移、试听并记录是否有意。未听或未核的区间保持未知。
- 可用 `app/prototypes/rfc006-natural-media-review/build-natural-review-pack.py` 生成带来源哈希的本机复核页：12 个画面段与 48 kHz PCM 听音窗口已按时间线配对；浏览器单个 H.264/AAC MP4 维持同文件音画同步，旁侧 WAV 单独提供同位深 PCM 听音。当前生成包位于 `app/build/external-media/natural-review-pack-20261212-final-r6/`；用 `serve-natural-review-pack.py --root <包目录> --port 8768` 启动 loopback HTTP 服务并打开 `http://127.0.0.1:8768/`，逐帧填写画面真值，试听 12 段并单独记录音画听感，再将 `reviews/` 中导出的画面／声音 CSV 和进度 JSON 附入本记录。`audit-natural-review-results.py` 可核验审核人导出的来源哈希、行顺序、标签完整度和样本限定的提示对照；仅审核人实际填写并保存的结果才算人工证据，自动化标签、模板、预览画面及机器分析均不算签核。抽样仅占影片 3.269%，抽样外仍未知。
- 检查动态图形与字幕在多画幅中的安全边距、字号、相位、遮挡和移动；关闭效果后与原始内容逐项对照。

### 声音与成片检查

- 在耳机和扬声器中分别试听对白／音乐／环境声处理前后，并检查声像、增益、关键点、淡入淡出、削波、噪声、混响尾音和对白掩蔽。对前瞻限制器分别记录峰值上限、起音与释放设置，并检查瞬态及尾音是否自然；不同设备的结果分别记录。
- 运行成片检查后，查看版本问题工作台的已检查区间、跨区间提示和复核状态；未列出的区间仍是未知。分别核对 `picture_gap`（所有可见画面轨道均无片段覆盖）与 `near_black`（预览像素近黑），并将黑帧、空隙／缺失、重复画面、静音、字幕问题、画面比例和音画偏移逐项回跳至编辑；确认每条发现都有时间／轨道依据。无提示不得作为艺术质量通过。
- 在独立作品副本中临时移走一个已引用画面原件和声音原件，并另测文件大小变化；检查预览计划是否分别报告状态、素材、轨道、片段和准确序列帧。使用定位入口核对时间线标记，再从同一提示打开片段编辑；最后恢复副本中的原件并确认可重新预览。不得在唯一原件或共享测试夹具上执行。
- 对每个导出先审阅输出尺寸、帧率、声道、码率、画幅和色彩变化；导出完成后独立解码，核对帧数／采样数、音画、字幕、来源／授权清单、已选原件及取消／失败后的恢复状态。

### Windows 100%／150% 与 Narrator

1. 在 Windows 显示设置中设为 100%，重启应用并打开序列管理、时间码、精剪、代理、调色、运动／遮罩、声音、成片检查和导出窗口。
2. 使用键盘完成打开、选择、编辑、确认、取消、返回和关闭。确认焦点次序与可见焦点一致，滚动容器会显示当前焦点，提示不会被截断。
3. 启动 Windows Narrator，以名称、角色、状态和值读取关键控件；记录读出的实际文字及遗漏／重复情况。
4. 将 Windows 显示缩放改为 150%，完整重复上述步骤。检查窗口最小尺寸、原生文件选择、按钮／字段标签、预览画面比例、对话框边界和关闭路径。

## 单次记录

| 字段 | 填写 |
|---|---|
| 日期与执行人 | 待填写 |
| 应用版本／Git 修订／构建日志 | 待填写 |
| Windows 版本与设备 | 待填写 |
| 缩放（100%／150%）／Narrator 版本 | 待填写 |
| 显示器型号／分辨率／HDR 校准状态 | 待填写 |
| 音频设备与输出格式 | 待填写 |
| 素材摘要、技术属性、授权 | 待填写 |
| 执行 AC／步骤 | 待填写 |
| 结果（通过／失败／未执行）及复现步骤 | 待填写 |
| 截图／记录文件路径 | 待填写 |
| 已知问题、负责人、复测版本 | 待填写 |

## 2026-12-14 自动化退出生命周期复核（非人工签核）

当前源码完整本机 CTest **151/151**，包含 `ProjectUiTests` **467/467**，均 0 失败／跳过；证据见 `app/build/rfc006-recovery-serial-20261211/rfc006-full-ctest-current-20261214-after-runtime-fix.txt` 和 `project-ui-results.txt`。这是自动化记录，不填写自然素材、实际设备或发行环境人工签核。

修复控制器与 QML 引擎的 C++ 析构顺序后，暂存 Windows 程序空闲 5 秒、正常关闭：5 个顶层窗口、0 个可见窗口、进程退出码 0、关闭前后 **0 条 QML TypeError**。当前机器仍报告 88 条 Windows 原生样式自定义警告。可复现日志与清单见 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-final-verified/`；此项仅证明本机自动化生命周期，不填写自然素材、显示／声音设备、Windows 150%／Narrator、干净机或许可负责人签核。用户仍负责 R6 画面／声音审核并提供导出；尚未收到审核文件。同一烟测器运行修复前二进制时在关闭阶段捕获 1214 条 TypeError／521 个位置并按预期判失败，清单位于 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-old-build-regression-check/manifest.json`。


为便于用户完成已确认的 R6 画面／声音审核，已按 README 将最新审核包 `app/build/external-media/natural-review-pack-20261212-final-r6/` 重新托管在 loopback `http://127.0.0.1:8765/`；页面 GET 返回 HTTP 200（259,129 字节）。服务会把画面 CSV、声音 CSV 和进度 JSON 写入该包的 `reviews/`，且避免覆盖先前导出；重启时该目录仍为空，因此尚无人工标签可审核。

## 2026-12-14 复核条件与复核页复查（非人工签核）

只读复查确认 Windows 11 Home build 26100、两台 1920×1080 显示器、系统 DPI 96（100%）；未发现 Narrator／其他读屏进程。Realtek 与 AMD 音频设备状态为 OK，但未进行试听。主机为 i7-13700F、16 核／24 逻辑处理器、约 32 GiB 内存、Radeon RX550；报告有 hypervisor，但 Sandbox／VirtualBox／VMware／QEMU 常见管理器命令不在 PATH。读取 Windows Sandbox 可选功能需要提升权限，本次没有取得该功能状态，也未启动干净系统。R6 页面仍以 HTTP 200 提供服务，导出目录有 0 个审核文件。原始只读观察为 `app/build/external-media/rfc006-windows-and-review-observation-followup-20261214.json`；这些事实不代替任何人工签核。

R6 复核页资源冒烟进一步检查 **602 个** HTML／缩略图／声音和音画预览 URL，均返回有效资源；对 12 个 PCM WAV 和 12 个同步 A/V 预览文件重新核对大小及 SHA-256，**24/24 匹配、0 错误**。HTTP 请求与报告保存在 `app/build/external-media/rfc006-natural-review-server-smoke-20261214.json`。该项确认你审核时素材可读，不代表已有人完成标签；`reviews/` 仍待你导出。

2026-12-14 UTC **09:33** 的当前接收复查再次发现正式 R6 `reviews/` 目录为 **0 个文件**；本机审核页 HTTP 200、259,129 字节，只绑定 `127.0.0.1`。你已确认由你本人完成画面／声音审核并导出；本记录尚未收到文件，因而不填写标签或质量结论。机器快照为 `app/build/external-media/rfc006-current-external-gates-recheck-20261214.json`。
