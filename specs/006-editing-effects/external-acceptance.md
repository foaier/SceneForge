---
title: RFC-006 外部条件与人工验收
doc_id: EXT-R006
rfc_id: RFC-006
version: 1.1-draft
date_created: 2026-12-08
last_updated: 2026-12-17
status: pending
---

# RFC-006 外部条件与人工验收

**2026-12-17 更新：**原构建目录中的 R6 包已缺失，本次已从同一摘要的源片恢复为 `natural-review-pack-20261217-r7/`，并修复窗口 10–12 导致的画面／声音错配。当前审核页仍为 [127.0.0.1:8765](http://127.0.0.1:8765/)，真人导出改存 `review-data/rfc006/`。旧版声音进度需重新试听，原浏览器记录保留。恢复、实际产品 3/3、工具回归及媒体解码证据见[本次记录](recovery-20261217.md)。以下 12 月 14 日的旧包路径、接收计数和 HTTP 状态均为历史记录，不作当前可用性证据；所有自然质量和人工条件仍未关闭。

本文件记录本机自动化可证明的范围和必须由实际素材、设备或发行环境确认的条件。固定依赖恢复后，初始全量快照串行构建 **141/141**、完整 CTest **150/150**，并在 QML 窗口修正后重建产品 **125/125**、完整 `ProjectUiTests` **465/465**；随后发现恢复目录其余 CTest 程序未保留，已将全量目标串行重建 **751/751**，核实 150/150 程序齐全后再次运行完整 CTest，结果 **150/150、0 失败，1912.67 秒**。最小窗口 QML 修正后的 `ProjectUiTests` 为 **465/465、0 失败／跳过，637129 ms**；2026-12-11 混音版本 A/B 测试加入后，又完整重跑为 **467/467、0 失败／跳过，585940 ms**。A/B 声音自动化与成片导出专项分别 **8/8**、**10/10**通过，实际输出 WAV 的版本差异、来源与摘要证据详见任务台账。当前完整 QML 结果见 `app/build/rfc006-recovery-serial-20261211/audio-ab-full-project-ui.txt`；基线和更早 465/465 记录仍保留为历史快照。全量 CTest **150/150** 早于本轮仅涉及 QML 测试与测试宿主检查器的改动；该改动后的完整 UI 已单独重新通过。恢复目录缺少测试二进制时产生的首次 `Not Run` 中断记录保留，不冒充失败断言或有效通过结果。自动化通过不自动构成 32 项 AC 的人工／外部集成签核。

本机版本为 Windows 11、Qt 6.11.2／MinGW 13.1.0。上述 CTest 完整 QML 基线运行于 Qt offscreen；2026-12-10 已另外执行 Windows QPA 实体窗口、原生文件窗口和 Windows UI Automation，并修正发现的焦点滚动、导入选择状态及测试期望问题。2026-12-11 用 Windows DPI API 检查当前连接的两台显示器均为有效 DPI 96（原生 100%），未设置 `QT_SCALE_FACTOR` 的 Windows QPA 序列编辑工作流 **20/20、0 失败／跳过，125543 ms**及效果工作流 **14/14、0 失败／跳过，29323 ms**通过。设备和测试观察记录在 `app/build/external-media/rfc006-windows-native-display-observation-20261211.json`，逐用例结果分别在 `app/build/rfc006-windows-native-system-100-minimum-window-20261211.txt` 与 `rfc006-windows-native-system-100-effects-20261211.txt`。新增 `picture_gap` 后，受影响的 `SequencePreviewTests` **1/1、147.41 秒**及完整 `ProjectUiTests` **467/467、594894 ms**也再次通过，详见任务台账。以上只证明本机自动化和当前原生 100% 配置下的工作流；此前 `QT_SCALE_FACTOR=1/1.5` 的结果仍不等于 Windows 系统真实切换 150%。UI Automation 也不等于 Narrator 实际朗读；当前未发现 Narrator 进程。开发目录中的依赖可供构建与测试，不等于干净机安装包。主机 CPU、内存、GPU 和 OS 原始记录见 `app/build/rfc006-review-host-20261210.json`。

2026-12-09 的主机检查记录：系统为 Windows 11 家庭版 64 位、build 26100；Windows 声音设备枚举出 Realtek High Definition Audio 和 AMD High Definition Audio 驱动，但没有执行物理耳机／扬声器试听。当前主机未发现 `WindowsSandbox.exe`；查询 Windows Sandbox 可选功能状态要求提升权限，因此本次不能据此断言该功能的系统状态，也未完成干净虚拟机安装。该段历史记录中的 FFmpeg 为 `n8.1.4-4-g49be4137df-20261206`，其 SHA-256 为 `BC679318C2F4DC6AA1F60081F99F1439AA91A66D4A953D51D1186FD753CABA0C`；包内有 LGPL v3 `LICENSE.txt`。2026-12-11 有效自动化快照改用并重新构建了固定 asset `855357352`，摘要和重建证据见任务台账；两个资产的结果不混用。FFmpeg 编译配置中的组件清单、最终发行包义务和许可／编码器审查仍待发行负责人核验。

| 外部条件 | 相关验收 | 当前证据与未决范围 | 关闭所需记录 |
|---|---|---|---|
| 自然视频与绿幕素材 | AC-EDIT-003、012、020、021、024；任务 010 | 2026-12-10 已从 Blender Foundation Mango 获取 CC BY 3.0 授权说明、720p MOV 与 1080p WebM 完整电影，以及同一现场镜头的 1920×1012 16-bit 现场 EXR 和带 alpha 清理板。MOV SHA-256 `EFA9062D9CDB7A338E40AD530DFDF234806743F29AE6A1A136B97ECE4E588E8F`，WebM `328253280A05E6B14A92F1F43D818D9B7D38AB5D3F6D5D98606198FD3DAEF2FF`。两种影片由 FFprobe 验证为 1280×534 H.264/MP3、24 fps 和 1920×800 VP8/Vorbis、24 fps。现场／清理 EXR 的 SHA-256 及源站 SHA-1：source 00000 `93B8478E2F436C56D8737F6921C789D5457AC4D20A8BB977BECF51917AB45A3E` / `4d819a8de806742d299b91e4fb61c5072773063a`；00020 `CED39BD5A277A7388FA24018DA16879B994502A4DF1C22A5DF7065BAFDA91E36` / `02ba5ccd95d7b25470b38d0c76dc56fbc1bd0f11`；00040 `B87E741DF4E2A8AAC56BADE3336E44C82F904E7C4EFD6CEDBD9996E7E9F43DA6` / `40d58c6863c19fdd0d4d0d110a1c3bd112029e0c`；cleaned 0001 `ADE037468AAF995F90EB70E02AC4CB6F7E2395896153BCAFC1A325CFA7C63704` / `8312516dc868f0349ec20446f2c3508f1da4ed9b`；0021 `5089FCB8088ECA38635170C73A19E1728CBA08F3036739E7404F6A7E8F9846EC` / `dd6c9e1a20eb6e014a5a828c29abef50b381ef5e`；0041 `710986682331162B9771E9ED79EC7653A75FC9C730A1B56ADD74DFE635E8DD31` / `c26a71e1269e7f25305c5bebdbbfbb518c68466c`。使用产品色键像素例程及清理板 alpha 对比三帧，人物区域 IoU 为 0.711–0.756，alpha MAE 为 0.137–0.159；软边误差仍明显。README 同时说明演员保留肖像和隐私权。指标、工具说明、日志和预览见任务台账及 `app/build/external-media/mango-shot-04_1a/`。相机 RAW MXF（每条 13–21 GiB）未下载；自然电影已用明确 Rec.709 审阅解释和 CFR 标准化副本完成六秒正式导入／预览／导出（3/3，597582 ms），并通过全部音画独立解码；第六轮十分钟时间线用同一影片创建五个视图、同步 48 kHz PCM 和标题，完整流程 **3/3、1,357,462 ms**，全范围 2 GiB 拒绝、62 ms 取消、原件 48/48 和回切原件 48/48；代理生成 **318,691 ms**，640×268 代理为 1,454,152,532 字节，代理短段 47 发布／1 跳过。输入／输出哈希与完整日志见任务台账。该结果证明当前构建下的长片代理流程和来源保持，不证明实时长片流畅度、绿幕边缘质量、自然误报率或人工质量门槛。该流程没有覆盖绿幕的最终产品界面复核，也没有合成审核人的逐帧签核或约定质量门槛。较早的 Wikimedia 超时记录 `app/build/rfc006-natural-media-source-check-20261209.txt` 不再代表目前没有授权样例。 | 使用含发丝、半透明、运动模糊和稳定移动的授权多镜头原件，由剪辑／合成审核人依据独立 alpha 或人工逐帧标记签核边缘；记录设备显示、复合背景、去溢色及稳定／跟踪结果，逐项比较关闭还原和原件 SHA-256。对演员肖像／隐私权的任何公开／再分发另行确认。 |
| 实际显示设备与色彩观感 | AC-EDIT-013、018、019；任务 009、014 | PQ→SDR 输出已有独立解码、Rec.709 元数据和实际首帧 PNG；HDR 显示变换另有像素真值、波形图／直方图同步证据。PNG 是 SDR 参考画面，不证明目标显示器亮度、色域、校准或跨设备一致性。 | 在记录型号、连接方式、OS 色彩设置和环境的实际 SDR／HDR 屏上查看来源与输出；注明 HLG/PQ 高光、肤色、黑位、字幕和分析视图的通过／问题，不将元数据当观感通过。 |
| Windows 100%／150% 与 Narrator | 任务 014 全部 UI AC | 已有 offscreen 基线及 Windows QPA 实体窗口／原生对话框／系统 UIA 证据。恢复依赖后 Qt scale 1／1.5 的效果窗口各 **14/14**、剪辑工作流各 **20/20**；另外用 DPI API 确认当前两台显示器均为原生 100%（96 DPI），未设置 `QT_SCALE_FACTOR` 的原生 Windows QPA 剪辑 **20/20**、效果 **14/14** 通过，修正最小窗口用例后完整 QML **465/465**。当前原生实测记录在 `app/build/rfc006-windows-native-system-100-minimum-window-20261211.txt`、`rfc006-windows-native-system-100-effects-20261211.txt` 和 `app/build/external-media/rfc006-windows-native-display-observation-20261211.json`。Qt scale 1.5 不是 Windows 系统 150%；本机当前没有 150% 屏幕配置，Narrator 未运行，也未执行完整人工 Windows 工作流。 | 在真实桌面补测系统 150%，并按 [人工验收步骤](manual-acceptance.md) 操作剪辑、效果、声音、检查、代理和导出窗口；用 Narrator 检查名称／角色／状态／值，保存 OS／版本、每项实际操作结果、截图及读屏／焦点问题。 |
| 实际声音设备与听感 | AC-EDIT-002、026、027；任务 011、013、014 | 自动 PCM 回归已验证均衡、压缩、降噪、混响、限幅、对白侧链及 BS.1770-4 分析。2026-12-11 新增产品 UI→复制混音版本→独立保存 −12 dB 整轨自动化→A/B/A 完整 PCM WAV 的端到端验证：B 峰值／RMS 相对 A 约下降 12 dB，A 前后输出摘要一致；来源 SHA-256 和版本身份写入清单。定向声音自动化 8/8、导出 10/10、完整 UI 467/467 通过，细节见任务台账及 `app/build/rfc006-recovery-serial-20261211/`。2026-12-10 对 Blender CC BY 3.0 完整电影解码的 48 kHz 双声道 PCM 全长扫描为 −11.651 LUFS、4×插值真峰值估计 +1.211 dBTP；编码／解码峰值不能单独证明实际削波。当前仍未执行物理耳机／扬声器试听、自然对白掩蔽／可辨识度判断，也未用用户对白；合成 A/B 夹具不能证明自然听感。 | 使用经授权且肖像／隐私允许本次试听的对白、音乐和环境声，分别经耳机和扬声器试听处理／旁路及对白优先混音；记录削波、底噪、混响尾音、对白掩蔽、设备型号、采样率和听者结论。 |
| 高分辨率／长片／复杂工程性能 | AC-EDIT-014、017、018、019；任务 006、009、014 | 已补充当前固定构建的五路同源长片压力样例：十分钟时间线含同一影片五个视图、同步 PCM、标题和代理／原件切换；全范围 2 GiB 预算拒绝 3 ms，取消 62 ms，原件短段 48/48，代理生成 318,691 ms，代理短段 47 发布／1 跳过，回切原件 48/48；采样的测试进程峰值工作集约 297.7 MB。该流程使用 1280×534 影片，不是 4096×2160 或五台独立相机，也未覆盖 GPU、温度、项目上限附近的完整工程或实时播放；准备时间约 22.6 分钟，作品总素材容量保持待确认。 | 用五路同步、UHD 源、长片、字幕／图形／效果和代理原件切换组合，记录机器规格、版本、内存／GPU、准备时间、预览掉帧、取消响应、输出和温度；覆盖项目允许上限附近的代表性规模。 |
| 干净机部署、第三方许可与编解码发行条件 | 任务 014；全部媒体输出 AC | 2026-12-11 的 **2156 文件、190 PE**暂存包为历史快照，不与最新重建包混用。当前候选包 `app/build/rfc006-runtime-review-candidate-current-20261214/manifest.json` 为 **2250 文件、190 PE、0 个未解析依赖、1,337,683,777 字节**；隔离 PATH 下 FFmpeg／FFprobe 启动检查通过。清单含 **42 个许可／通知文件（7,886,855 字节）**，包括 PDFium、Qt SPDX、FFmpeg、MLT 与 dlfcn 文本；FFmpeg 为 n8.1.4-6-gb017be31ff-20261209，禁用 libx264/libx265，启用 OpenH264 和多个硬件／外部编码接口；MLT GPL/GPL3 与 `MOD_PLUSGPL` 均关闭。包内 Windows QPA 5 秒启停复验退出码 0、QML TypeError 0 条，仍有 88 条 Windows 原生样式定制警告；报告在同目录 `app-startup-smoke/manifest.json`。状态明确 `cleanMachinePassed:false`、`releaseLicenseApproved:false`；**未完成**干净 Windows 安装、嵌入式组件对应源码／替换／重链接审查或最终许可批准。完整配置、逐文件 SHA-256、组件文本和审计待办均在该候选目录；详见续验记录。 | 固定最终二进制及来源／哈希／配置；逐组件核对 Qt、FFmpeg、MLT、OpenCV、编译运行库和实际启用编码器的许可证与义务；生成随包声明；在无开发工具／缓存的 Windows 虚拟机或干净实体机安装、启动、导入、预览、导出并检查缺库恢复。由具备资格的发行／法务负责人记录结论。 |

2026-12-14 当前 R6 接收状态：用户已确认由其本人完成审核，但最新只读复查时权威 `final-r6/reviews/` 仍为 **0 个导出**；服务只绑定 `127.0.0.1:8765`，页面返回 HTTP 200。该事实不表示用户没有审核意图，只表示本次验收尚无可审计文件。最新清洁环境路径／命令复查同样未发现本地 VM 管理工具，Windows Sandbox 功能状态仍未知（查询需提升权限）；证据为 `app/build/external-media/rfc006-current-external-gates-recheck-20261214.json`。自然素材／设备／发行条件状态保持 pending。

## 2026-12-11 自然素材画面提示密度抽样

使用当前产品构建对 Blender Mango `Tears of Steel` Rec.709 审阅副本运行完整序列预览分析，抽取 source 帧 0–47、1600–1647、3200–3247、4800–4847、6400–6447、8000–8047、9600–9647、11200–11247、12800–12847、14400–14447、16000–16047、17572–17619。共 **12 个分布式两秒窗口、576/17,620 帧（3.269%）**，不重叠并覆盖影片首尾。Windows QPA 产品测试 **3/3（含初始化／清理）、0 失败／跳过，695.808 秒**通过；发现范围通过抽样窗口边界检查，报告未截断。全文日志和解析后的 JSON 摘要分别为 `app/build/external-media/rfc006-natural-finding-density-distributed-final-20261211.txt`、`app/build/external-media/rfc006-natural-finding-density-distributed-final-20261211.json`；复跑命令见自然素材复核 README。

产品报告 5 条 `repeated_preview_frame`：`[0,37)`、`[38,40)`、`[41,44)`、`[45,48)`、`[17572,17620)`；以及 2 条 `motion_blur_risk`：`[11201,11205)`、`[11205,11207)`。这 7 条是需要复核的线索，不等同已确认问题。逐帧标签模板 `app/prototypes/rfc006-natural-media-review/natural-finding-label-template.csv` 预列全部 576 帧的时间码和产品线索，但人工真值字段保持空白。抽样帧尚无人工真值标签，也未覆盖代表不同自然运镜、黑帧、字幕及音画偏移的完整样本集；因此仍不能计算误报率／漏报率或签核画面质量。审核人需逐帧标注并对照原画面、声音与版本工作台提示，相关条件继续未验收。

使用固定 FFmpeg 对 Rec.709 审阅副本完整解码并生成全片 `framemd5` 后，5 个 `repeated_preview_frame` 区间中的源帧摘要都逐段完全相同，证明这些提示对应全分辨率下真实重复／保持帧。17,620 帧列表和独立分段比对证据见 `app/build/external-media/tears_of_steel_review_cfr709.framemd5` 与 `app/build/external-media/rfc006-natural-finding-density-source-hash-20261211.json`。这不能判断停帧是否为有意剪辑或缺陷，也不改变逐帧人工复核要求。

## 2026-12-12 五路独立输入本机证据补充

重新运行的 `SequenceMulticamRenderTests` **1/1、160.93 秒、0 失败**覆盖两组五个不同解码文件及原生画面／输出格、同步 PCM、取消、源变化和代理检查；产品多机位窗口在 Windows QPA、Qt scale 1.5 **6/6、0 失败／跳过**。证据、夹具差异和精确日志路径见[任务台账](tasks.md)及[本机验收索引](local-acceptance.md)。该自动化弥补了此前“仅有同源影片五视图压力流程”的描述缺口，但使用测试图案而非五台自然摄影原件，也没有 UHD 长片综合负载、实体设备试听或现场性能数据。AC-EDIT-017 的五路本机产品链路已有通过证据；TASK-R006-014 仍须真实独立相机、代表性复杂工程和设备／发行条件验收，不能据此关闭。

随后界面用例增加预览图片已加载、五个机位格及输出格在图像范围内、只有机位可选择的断言；修订后的 Qt scale 1.5 Windows QPA 专项 **6/6、36.778 秒**通过，日志为 `app/build/rfc006-recovery-serial-20261211/rfc006-multicam-viewport-assertions-20261212.txt`。几何断言加强本机界面证据，但不改变真实五机位、UHD 复杂工程和物理设备验收仍待完成的状态。

在 576 个抽样帧内，用全分辨率相邻原始解码帧摘要是否完全相同作为机器参考标签，与产品的 `repeated_preview_frame` 按帧比较，得到 **93 TP、0 FP、0 FN、483 TN**（该属性的精确率／召回率均为 1.0）。数值只说明产品在此样本中准确标记了字节完全相同的解码帧，不衡量剪辑意图、可接受停留、运动模糊提示或真实制作缺陷。机器比较 JSON 为 `app/build/external-media/rfc006-natural-finding-density-repeat-comparison-20261211.json`；标注模板已加入 `machineRawFrameRepeat` 一列，机器参考与 `truthRepeatedFrame` 人工审核值分开保存。

## 2026-12-12 自然声音分析与画面窗口联合复核

将配套的授权影片 PCM WAV 导入同一产品序列，在上述 12 个窗口内运行完整预览声音分析。Windows QPA 测试 **3/3（含初始化／清理）、0 失败／跳过，1,316.090 秒，退出码 0**；每个 48 kHz 双声道报告的起止采样与对应 24 fps 画面区间一致，且声音提示均带有回跳到实际声音片段的目标。画面提示及窗口边界结果与先前抽样运行一致。日志与机器摘要分别为 `app/build/external-media/natural-audio-findings-distributed-20261211.txt` 和 `app/build/external-media/natural-audio-findings-distributed-20261211.json`。

抽样产品声音报告包括 3 个声道级 `full_scale`、2 个 `true_peak`、2 个 `low_level`、2 个 `quiet_interval` 线索。它们表示测量结果，仅供试听定位；本机没有因此完成音频听感、削波失真或对白可懂度签核。WAV 的 35,236,467 个采样比视频对应的 35,240,000 个序列采样少 3,533 个（约 73.6 ms），因此最终窗口末端有源覆盖缺口。两个资产都放在序列起点不证明其原始口型／声学同步；实际偏移、各提示是否有意及是否需修改仍待人工审核。576 帧模板真值继续为空，抽样范围外也未知；AC-EDIT-006／027、TASK-R006-013 与 RFC-006 整体验收仍未通过。

另用 `app/prototypes/rfc006-natural-media-review/verify-natural-audio-preview.ps1` 直接读原 WAV，按预览实际的 24→16 位输出转换独立计算每个双声道窗口。SHA-256 和 PCM 结构核验通过，24 组通道／窗口峰值与 RMS 均与产品报告完全相同；由源样本推导的 3 个 `full_scale`、2 个 `low_level`、2 个 `quiet_interval` 声道提示数量一致。机器结果保存在 `app/build/external-media/natural-audio-source-crosscheck-20261212.json`。该比较不独立验证产品 4×真峰值估计，也不判断提示是否有意或音质是否可接受。

固定 FFprobe 对原 MOV 报告视频和 MP3 音轨均从 `start_pts=0` 开始；视频长 734.166667 秒，音轨长 734.093061 秒。提取 WAV 为 734.093062 秒，因此声音流比画面短约 73.606 ms；来源、审阅副本、PCM 和探测器的摘要／流字段保存在 `app/build/external-media/natural-audio-sync-probe-20261212.json`。时间戳只能说明容器报告的起点相同和音频尾部较短，不能证明口型、对白或效果声实际同步。该项仍须人工试听或提供已知偏移参考。

2026-12-12 已生成本机逐帧／听音审阅包：`app/prototypes/rfc006-natural-media-review/build-natural-review-pack.py` 校验自然电影审阅副本及 PCM 来源摘要后生成 576 张抽样帧、12 段逐样本坐标对齐的 AAC／H.264 短片和 16-bit PCM WAV，并在 `app/build/external-media/natural-review-pack-20261212-final-r6/manifest.json` 保存输入与各片段哈希、流字段和样本范围。固定 FFprobe 复核 12 个短片都为 48 帧、两条媒体流均 `start_pts=0`；Edge 对正式 R6 页加载的 576 张图、12 个视频及 12 个 PCM 播放器均达到 `readyState=4` 且无解码错误，隔离副本表单、进度备份和三类导出也均已验证。Loopback 服务只绑定 `127.0.0.1`，按抽样帧序和 PCM 窗口坐标核验导出；浏览器备注 CSV 转义、来源 SHA-256 字段与跨域提交拒绝均通过。新增 `audit-natural-review-results.py` 后，**6/6** 个合成审计测试通过，覆盖空白／完整标签、样本混淆矩阵、批准来源摘要与 CSV 哈希、行顺序及非法标签；自动化哨兵 CSV 被正确判为不完整，不能代替人工签核。实际生成包在 2026-12-12 由本机自动化打开于 Edge；目前没有人工标签或审核人签核，机器提示仍不是真值，抽样外与自然素材误报率／漏报率保持未知。阅读操作见 [人工验收步骤](manual-acceptance.md)；项目 CC BY 3.0 许可不含演员个人肖像／隐私的发布权。

人工标注表现已增加 `productAudioCueRules` 列，将声音提示报告区间映射到对应源帧，以便在同一 CSV 与画面真值并列复核。它不指出精确声学事件采样点；空白表示该帧没有被产品报告区间覆盖，不能解释为无声音问题。人工 `truth*`、剪辑意图、是否需修改、审核人及备注列均保持空白。

## 最终 AC 验收记录

以下各 AC 的任务级自动化与实现细节引用 [任务台账](tasks.md) 中对应任务和实际日志。全量默认目标 **751/751**、完整 CTest **150/150、0 失败**的构建快照早于新增声音 A/B QML 场景；新增场景和测试宿主 WAV 检查器改动后，完整 `ProjectUiTests` **467/467、0 失败／跳过**。相关日志和前后快照详见本文件开头及[任务台账](tasks.md)；更早 141/141 增量构建、150/150 与 465/465 运行均保留，不能混作同一次运行。此前 2026-12-10 的 0 字节 `SequenceAssemblyTests.exe` 补测过程也保留在任务台账中。即使全量自动化成功，也不等于逐项 AC 人工签核、自然素材误报检查、实体设备验收或发行验收；最终集成验收仍未通过。

| AC | 当前自动化／本机证据范围 | 最终集成／人工状态 |
|---|---|---|
| 001、004、008、009、016、023、025、028 | 任务 002–005、008 的精确位置、版本历史、轨道锁定、精剪、时间码和效果栈回归 | 待 014 总体验收 |
| 002、010、017、026 | 多轨混音、多机位、对白定位与序列回归；声音处理器、频谱降噪、lookahead 限幅器、按实际对白电平侧链、BS.1770-4／EBU R128 单／双声道综合响度及真峰值估计均有本机 PCM 证据，可定位到序列帧。新增 A/B/A 产品混音版本端到端导出证明不同版本实际 PCM 有 −12 dB 级差异，未编辑版本前后摘要稳定 | AC-EDIT-026 的自然素材处理前后共同试听、设备听感、对白掩蔽／清晰度人工判断仍待验 |
| 003、011、012、020、021、024 | 遮罩、色键、效果顺序、关键帧、稳定／跟踪修偏和实际解码像素测试 | 自然素材质量待验 |
| 005、007、015、029、031、032 | 012 的单轨 MP4、完整序列混音 PCM WAV，以及选定流 PNG 抽帧／完整声音浮点 WAV 提取均有独立解码、取消／不覆盖／来源清单证据；新联合 UI 测试已将抽帧／声音提取输出导入剪辑并以名称、摘要核对到成片来源，导出清单现含实际使用的图片来源 | 独立素材转换／压缩／尺寸／方向／裁切、视频拼接／合声／换轨及逐项失败恢复已在本机实现，MediaProcessingTests 和 QML 专项有通过证据；每种编解码的外部素材／发行部署仍待 014，提取 WAV 检查不替代音质听感验收 |
| 006、027 | 逐句源声音检查与预览区间混音声音线索可按序列帧定位；`picture_gap` 按所选区间内所有可见视频轨道的片段范围取并集，单独报告未覆盖时间并回跳到两侧最近可见片段；`near_black`／相邻相同画面、已核验素材与版本画幅差异、字幕／图形静态框相交、短窗口相邻帧全局位移反向、运动模糊及已确认视听同步组的结构偏移均有本机提示。2026-12-12 当前工作区重新运行核心预览 CTest **1/1、148.34 秒**；当前快照完整 UI **467/467、585940 ms**通过。核心用例另验证缺失／大小变化素材的报告字段，以及画面空隙按可见轨道覆盖并集计算后的定位目标。授权电影的产品抽样覆盖 **576/17,620 帧（3.269%）**，得到重复帧与运动模糊线索；按全分辨率相邻帧哈希核验，重复帧属性为 **93 TP、0 FP、0 FN、483 TN**。5 个重复帧区间均经 FFmpeg 全片解码摘要确认。同次 12 窗口预览还测量了 48 kHz PCM 混音；独立源样本复算与产品每声道峰值／RMS **24/24 组完全一致**，`full_scale`／`low_level`／`quiet_interval` 计数匹配。原 MOV 容器视频与 MP3 起点均为 `start_pts=0`，但音频短约 73.6 ms；不检测实际口型或声学同步。画幅线索阈值为相对差异 >0.5%；抖动只在 48×27 缩小采样图搜索 ±2 像素且须满足多次反向位移条件；运动模糊使用缩放亮度拉普拉斯方差 <500 并要求可信位移；静态框不分析字形或动画位置。提示状态按作品／版本／修订持久化；完整播放区间会加入版本问题工作台，多区间可汇总、重跑替换、重开恢复并记录区间状态 | 工作台存储／迁移、真实设备预览专项和实际 UI 已有本机证据；未检查区间明确保持未知。机器帧哈希只核验字节相同的重复帧，不判断创作意图。576 帧尚未人工标注，抽样外未知；自然手持／运镜误报率、自然口型／声学偏移和人工复核仍未执行。自动化不证明字幕可读性、作品意图或设备听感；AC-EDIT-006／027 与 TASK-R006-013 仍不通过 |
| 013、018、019、022、030 | 009 的调色／支持矩阵／未知字段及波形图、直方图同步；012 对 PQ 输出完整解码并检查 Rec.709 PNG | 色彩显示设备观感待验 |
| 014、018、029、030、031、032 | 006／009 的代理、高分辨率、规模边界、输出和媒体支持状态已有专项证据 | 五路／长素材复杂组合和总体验收待 014 |

AC 分组用于索引，不消除各 AC 单独检查。任务 010–014 尚未关闭，相关 AC 的自然素材、设备听感、平台可访问性、规模性能和发行环境条件仍待验；虽然当前本机全量测试通过，仍需记录对应 AC 的真实输入身份和人工结果后才能签核。

## 2026-12-11 自然绿幕补充复核

已按官方清单重新恢复同一 Blender Mango 04_1a 镜头的三帧 16-bit EXR 现场图和对应清理板；本地六个文件的 SHA-1 均与 Xiph 官方 SHA1SUMS 匹配。16-bit 转换与 RGBA64 解码命令、完整 SHA-256、指标和复合图保存在 `app/build/external-media/mango-shot-04_1a/`。工具 clean rebuild 的 7/7 构建输出为 `app/build/external-media/rfc006-natural-media-review-build-20261211.txt`；81 个参数组合为 `mango-shot-04_1a/parameter-scan-81.csv`，三帧默认／比较参数结果为 `mango-shot-04_1a/baseline-vs-tuned-20261211.txt`。FFV1 16-bit 试片按当前支持矩阵被拒绝；只有明确转换为 8-bit YUV420 并带 BT.709 标记的审阅副本进入产品工作流。副本 `natural-greenscreen-3frames-709.mkv` SHA-256 为 `0A5DBBACA41C04452F79D8EE33DB8DFE836F65891B861BBF39BB517E16734C9E`，1920×1012、H.264、25 fps、3 帧。这种色彩转换是复核素材解释，不声明原 EXR 的制作色彩空间，也不放宽对未知色彩的拒绝。

正式产品内核离线扫描和产品序列预览均已验证。沿用产品默认色键参数时人物区域 IoU 仅 0.389–0.450；人工扫描后所选参数把三帧人物 ROI alpha MAE 降至 0.085–0.107、IoU 提至 0.714–0.761，但软边 MAE 仍为 0.437–0.481。自然产品 UI 流程导入、取色、参数确认及三帧预览已执行并保存 `natural-greenscreen-product-preview.png`。当时新增 QML 的修订断言尚无测试退出码；后续独立运行的 8／10-bit 正式产品专项已取得 **4/4** 结果，见本文件“10-bit 绿幕产品复核”段及任务台账。自动像素断言确认背景／主体存在，不构成合成审核人对边缘、去溢色、运动模糊、误报率或作品观感的签核，也不关闭 AC-EDIT-020/021 或 TASK-R006-010。

当时检查曾发现恢复构建目录和固定依赖暂时不可用；该记录描述的是恢复前的中间状态。固定依赖与构建目录随后已恢复，新的构建、全量 CTest、完整 QML 及自然素材专项分别记录在下方更新和[任务台账](tasks.md)中；不再以此中间状态代表当前工作区。

外部关闭条件保持：由授权审核人在显示器上查看包含发丝、半透明和运动模糊的多帧素材及复合背景；记录逐帧质量标准、错误透明／残绿、关闭与还原、前景保留、独立清理板对比和结果签名。演员肖像和隐私仍不包含在素材 CC BY 3.0 授权内，公开或再分发需另行许可。

2026-12-11 复跑补充：QtTest 的 QtQuick.Window 需要固定 Qt QML 模块目录；README 已加入 QML_IMPORT_PATH。首次配置因依赖缺失中止；之后通过 GitHub Release API 恢复 PDFium 160.0.8179.0 并按发布摘要校验，重建 zlib 1.4／libzip 1.12.1 及 OpenCV 4.12.0/contrib 固定提交。初次完整 QML 回归因 CMake 未启用 OpenCV 工作进程而为 462 通过／3 失败；启用并构建固定运动依赖后，运动专项 CTest **4/4**、运动界面专项 **5/5**通过，完整界面复跑 **465/465、0 失败／跳过**。自然绿幕产品链路测试在设置 QML_IMPORT_PATH 后 **3/3、0 失败／跳过**，复跑再次 **3/3**通过。首轮依赖及 QML 导入失败记录均保留，完整证据见 [RFC-006 任务台账](tasks.md) 和 app/build/external-media/。

以上 8-bit 结果确认本机正式产品对三帧 BT.709 审阅副本的导入、色键取样、确认写入和播放路径；当时记录中的“修订断言尚未取得退出码”已由后续固定构建下的专项运行覆盖。外部合成审核人尚未检查软边／发丝／运动模糊、关闭与还原或更广素材误报，也没有签核逐帧质量门槛；因此自然绿幕质量和 AC-EDIT-020/021 仍未通过。

## 2026-12-11：固定依赖恢复后的 10-bit 绿幕产品复核

固定依赖及恢复目录 `app/build/rfc006-recovery-serial-20261211/` 已恢复。固定摘要下完整产品／测试构建 **141/141**，完整 CTest **150/150、0 失败**；随后修正字幕确认窗口的 Escape 关闭行为，重建完整产品 **125/125**，并对完整 `ProjectUiTests` 复测 **465/465、0 失败／跳过**。本条 10-bit 复核使用该修正后的同一产品构建，不将此前暂时缺失目录的记录误报为当前状态。

由 04_1a 三帧现场 EXR 的 sRGB 16-bit PNG 显式转换生成 FFV1 `yuv420p10le` 审阅 MKV，独立 FFprobe 确认 1920×1012、10-bit、BT.709、电视范围、逐行、25/1 fps、1:1 像素比例、左色度位置；文件 SHA-256 `FDA1F42BA02BD7810023BC543D1CAFE5C0831D40E0F160CFF72BA000110F38D3`。色彩转换命令、输出摘要和探测 JSON 在 `app/build/external-media/mango-shot-04_1a/natural-greenscreen-10bit-conversion-20261211.txt` 与 `natural-greenscreen-10bit-ffprobe-20261211.json`。

更新后的 [自然绿幕产品链路测试](../../app/prototypes/rfc006-natural-media-review/tst_naturalgreenscreen.qml) 以独立数据行分别完整运行 8-bit H.264 与 10-bit FFV1，断言产品实际解码报告像素格式／位深，经过来源导入、取色、保存色键和三帧预览，并检查背景／主体像素。Windows QPA、Qt scale 1 下 **4/4、0 失败／跳过，20,490 ms，退出码 0**；完整记录 `app/build/external-media/mango-shot-04_1a/natural-greenscreen-8-and-10bit-product-workflow-20261211.txt`，两个预览截图保存在同一目录。

产品现在有此转换审阅副本的 10-bit 解码及预览证据；这不证明 10-bit 发行输出、原 EXR 母版色彩空间、自然边缘质量或其他编码部署通过。自然绿幕画面仍可见残余绿幕；独立清理板比较的软边误差仍明显，且没有签核阈值／审核人结论。演员个人肖像／隐私授权、自然对白设备听感、自然误报率、真实 Windows 显示缩放与 Narrator、干净机安装以及发行许可仍待外部验收，TASK-R006-010–014 未因此关闭。

2026-12-11 复核补充：11 帧运动样本和三张独立静帧的对照中，当前 sRGB RGB 色差方案仍是重要误差来源，改测对手色／YCbCr、线性 YCbCr、局部颜色修正后软边 alpha MAE 仍约 **0.49**，故没有把这些算法实验写入正式效果。对现有产品参数做跨样本微调后，将羽化半径从 2 px 提至 3 px，使 11 帧人物软边 alpha MAE 从 **0.47156** 降至 **0.46442**，人物 IoU 从 **0.75195** 升至 **0.75701**，强绿区不透明比例从 **0.04620** 降至 **0.04387**；三静帧软边 MAE 均值从 **0.46538** 降至 **0.45827**。此处 3 px 指 1920×1012 审阅原片尺寸；在 640×338 输出画幅中 `feather=0.003` 约为 1 px。产品自然素材专项现以该参数运行并通过 **5/5**。复测同时修正了 QML 像素探针原先将弹窗图像映射到主窗口／未滚动内容位置的问题；有效测试滚动图像进入视区后，从真实预览窗口取样，检查背景透明和主体保留。详细数据、失败历史、专项日志及截图见[任务台账](tasks.md)。该小幅指标改善并未清除自然画面中的残绿，也没有质量阈值或合成审核人签核；自然抠像外观仍未通过，TASK-R006-010 继续开放。

2026-12-12 继续检查评分模型时，将 `compare-chromakey-models.py` 限定为离线对照：只用 source 00020 拟合，在 source 00000／00040 两张邻帧上测试 7 种 RGB／色度／绿分量单特征模型，不将参数写入产品。六个 RGBA64 输入长度均为 15,544,320 字节，报告中的 SHA-256 经复算匹配；同一输入的复跑 JSON 字节完全一致（SHA-256 `3aa9087bde91415c9c75d49e0658c6509cb9cf05e2f3b4f50c65d328b3362a64`）。留出帧中 `green_dominance` 平均改善人物 ROI alpha MAE 约 0.0040，但软边 MAE 平均恶化约 0.0053；sRGB 距离虽使强绿区不透明比例下降约 0.00394，软边误差未改善。完整数据见任务台账及忽略目录 `app/build/external-media/mango-shot-04_1a/chromakey-model-comparison-20261212.json`。这两张邻帧和清理板 alpha 不是自然作品的普遍真值，结果没有证明模型优于现有参数，更没有质量阈值或审核人签核；TASK-R006-010 与 AC-EDIT-020／021 仍未通过。

随后以 source 00020 拟合 RGB 距离／绿分量混合 matte 的权重，并冻结参数评估两张静帧留出图和 11 张同镜头连续运动帧。候选在 11 帧均值上将人物 ROI MAE **0.09175→0.08928**、软边 MAE **0.46365→0.46229**、强绿不透明比例 **0.06038→0.05663**；两张静帧的软边 MAE 则略差 **0.45061→0.45147**。10 个相邻帧对的时序 alpha 误差均值略降（人物 ROI **0.013662→0.013545**，参考软边 **0.155626→0.155478**）。报告含 14 帧来源哈希、配对参考指标和 10 个时序比较，复跑逐字节一致（SHA-256 `91512f7a0daf352a439153ec3e026bc180a6cb92416eb3526856f955b2c5ee30`），见 `app/build/external-media/mango-shot-04_1a/chromakey-matte-ensemble-20261212.json`。同一镜头的 11 帧不足以证明跨素材稳定；改善幅度小，仍未建立逐帧阈值或取得合成审核人／创作者签核，且没有接入正式产品。TASK-R006-010 与 AC-EDIT-020／021 仍未通过。

### 2026-12-11：原生 Windows 100% DPI 与最小窗口复核

最小窗口 QML 用例此前尝试把主窗口改为 800×600，但产品声明的 `minimumWidth`／`minimumHeight` 为 900×620，Windows 实际将窗口夹回最小尺寸；原测试未检查请求尺寸是否生效。现将用例改为显式采用产品的 900×620 最小尺寸并断言最终几何，名称更新为 `test_keyboardAtMinimumWindowSize`。当前 Windows 原生 100% DPI、无 `QT_SCALE_FACTOR` 的实体 QPA 序列编辑工作流 **20/20、0 失败／跳过，125543 ms**、效果工作流 **14/14、0 失败／跳过，29323 ms**；无无法设置几何的警告。修正后的完整 `ProjectUiTests` 再次 **465/465、0 失败／跳过，637129 ms**，CTest **1/1、638.75 秒**通过。日志分别为 `app/build/rfc006-windows-native-system-100-minimum-window-20261211.txt`、`rfc006-windows-native-system-100-effects-20261211.txt`、`rfc006-project-ui-after-min-window-test-fix-20261211.txt`，逐项 QML 结果在 `app/build/rfc006-recovery-serial-20261211/project-ui-results.txt`。

本次读取显示两台屏幕均为 1920×1080、96 DPI／100%；Narrator 当前未运行。枚举到 Realtek High Definition Audio 和 AMD High Definition Audio Device，但没有进行物理耳机／扬声器试听。主机当前没有原生 150% 显示设置，因此仍未完成 Windows 系统 150% 实测；这些观察和明确限制保存在 `app/build/external-media/rfc006-windows-native-display-observation-20261211.json`。该记录不替代 Narrator 朗读、显示观感、设备听感或人工可访问性验收，TASK-R006-014 继续开放。

### 2026-12-11：连续 11 帧自然绿幕产品预览（未签核质量）

本机使用 04_1a source 60–70 的连续自然运动帧重建 10-bit FFV1 `yuv420p10le` 审阅副本；FFprobe 完整解码确认 11 帧、25/1 fps、BT.709、`chroma_location=left`、`sample_aspect_ratio=1:1`。Windows QPA 产品界面专项在 Qt scale 1 下 **5/5、0 失败／跳过、30,748 ms**通过，包括 8-bit／10-bit 三帧副本及连续 11 帧导入、色键取样、编辑保存和完整产品预览；逐项运行结果与输出摘要见 [任务台账](tasks.md) 和忽略目录 `app/build/external-media/mango-shot-04_1a/natural-greenscreen-contiguous-10bit-rerun-20261211.txt`。产品通用画面分析处理了 11 帧且无发现，但当前规则不检测色键残绿／边缘质量；预览截图仍显示明显残绿／溢色。因此它只验证产品解码和连续运动播放路径，不能作为边缘、发丝、半透明、运动模糊、误报率或画面观感通过。此前缺少明确色度位置／像素比例而被拒绝的测试记录保留，不降低产品对未知属性的拒绝规则。

连续播放仍不替代合成审核人依据独立 alpha 或人工逐帧标注完成签核。对应的 60–70 帧离线测量中，人物 ROI IoU 为 0.741–0.770、人物软边 alpha MAE 为 0.466–0.479，且约 7.0% 的强绿输入像素仍保留不透明 alpha；逐帧原始数据见 `natural-greenscreen-motion-metrics-20261211.txt`。这组量化结果与截图共同说明目前自然镜头质量未达可签核状态。所用 Blender Mango `CC BY 3.0` 不授予影片演员肖像／隐私公开和再分发权；源片只保留在本机审阅目录，任何对外展示仍需另行权利许可。TASK-R006-010、013 与 014 继续开放。

## 2026-12-12 UHD 合成输入补充证据

当前恢复构建新增并通过 `SequenceMulticamUhdRenderSmokeTests` **1/1、15.72 秒**：五个不同的 3840×2160／25 fps／4 帧 FFV1 `testsrc2` 输入（合计 **8,020,630 字节**）经过产品的同步、多机位规划和渲染工作进程，输出四帧 1920×1080 网格。该用例打印源字节数、准备时间 **5,734 ms**、渲染／读取时间 **141 ms**，并检查所有输入格与所选输出格。包含此冒烟项的完整 `SequenceMulticamRenderTests` **1/1、175.45 秒**通过；日志见[本机验收索引](local-acceptance.md)与任务台账。

这仅是短时合成 UHD 媒体路径的机器证据，不能证明长 UHD 源、五台真实独立摄影机、长时间实时播放、GPU／热状态、字幕与复杂效果组合或项目规模上限性能。要关闭 TASK-R006-014，仍须记录真实机器规格和自然输入下的长时复杂工程结果，并完成真实显示器／声音设备、Windows 150% 与 Narrator、干净机安装及发行许可负责人签核。此补充不改变 014 或 RFC-006 整体验收仍待处理的状态。

## 2026-12-12 当前快照完整自动化结果

本机恢复构建的完整串行 CTest 为 **151/151、0 失败、1,878.63 秒**，包含两项多机位渲染及完整 `ProjectUiTests`。记录在忽略构建目录 `app/build/rfc006-recovery-serial-20261211/rfc006-full-ctest-current-20261212.txt`。它验证当前自动化，不满足外部条件表中的自然素材人工签核、实体屏幕／声音设备、Windows 150% 与 Narrator、清洁安装或许可负责人的审核；TASK-R006-010–014 和 RFC-006 整体验收继续 pending。

## 2026-12-14 当前外部设备与人工资料状态

今日复查两台连接显示器仍为 96 DPI／100%，Narrator 未运行；音频设备枚举为 Realtek 与 AMD 输出设备，但没有实施耳机或扬声器试听。R6 复核页在 loopback HTTP `127.0.0.1:8768` 返回 200，`reviews/` 目录仍没有任何审核导出。主机报告 hypervisor 存在，但未发现 Windows Sandbox、VMware、VirtualBox 或 QEMU 管理器，也没有 Sandbox 配置；没有执行干净机安装。详细原始机器观察为 `app/build/external-media/rfc006-windows-and-review-observation-20261214.json`。它只证明复核材料可访问和当前主机状态，不能作为任何人工签核或系统 150% 证据；待办状态不变。

## 2026-12-14 当前暂存包与人工审核负责人

针对当前恢复构建重新暂存后，PE 静态依赖闭包为 **2250 个文件、190 个 PE、0 个缺失依赖**；隔离 PATH 下 FFmpeg／FFprobe 启动检查通过。生成式 `SceneForge` QML 模块已进入包。首次 12 秒启动日志中的 **1214 条 QML TypeError** 后经逐行时序核验，证实只在正常关闭时出现；原因是服务控制器先于 QML 引擎析构。该记录是修复前历史，最终修复及反向回归见下文[退出生命周期复核](#2026-12-14-产品退出生命周期修复后的复核)，不得再作为当前启动状态。清单 `app/build/rfc006-runtime-review-shipped-qml-20261214/manifest.json` 将 `cleanMachinePassed` 与 `releaseLicenseApproved` 保持为 false。静态依赖闭包和隔离 CLI 结果不证明干净机安装或发行条件通过；此前记录的 2156 文件旧包数据仍作为历史审计，不与本次 2250 文件包混算。

自然素材人工审核由用户本人负责并将提供 R6 导出；截至本记录，`reviews/` 目录尚无导出。收到后按 R6 审计画面 576 行、声音 12 个窗口和进度 JSON。审核导出只覆盖标注样本，576 帧占全片 3.269%，样本外仍未知；导出本身也不能替代实际显示设备、耳机／扬声器、Windows 150%／Narrator、复杂独立机位性能、干净机安装或具资格负责人的发行许可审核。

以下为修复前的诊断记录，保留相关暂存清单和日志以便追溯：按 `rfc006-runtime-review-final-source-20261214`、`rfc006-runtime-review-clean-source-20261214` 与 `rfc006-runtime-review-followup-clean-20261214` 三次重建复查，曾观察到正常关闭时的 1214 条 TypeError；上下文对象探针、`ComponentBehavior: Bound` 与临时计时探针没有定位根因，试验代码均已撤回。后来逐行读取进程管道并发送 `WM_CLOSE`，才确认空闲 5 秒为 0 条、关闭阶段出现 1214 条；最终对象析构顺序修复及修复前后反向验证见下文。以上失败快照不代表当前修复版仍有启动／空闲期 TypeError。

用户已确认由其本人完成 R6 画面／声音审核并提供导出；收到文件后按 R6 审计画面 576 行、声音 12 个窗口及进度 JSON。该导出仅覆盖抽样标注，576 帧占全片 3.269%，样本外仍未知；也不能替代实际显示设备、耳机／扬声器、Windows 150%／Narrator、复杂独立机位性能、干净机安装或具资格负责人的发行许可审核。

## 2026-12-14 产品退出生命周期修复后的复核

旧暂存包的 1214 条 QML TypeError 已定位为窗口关闭时控制器先于 QML 引擎析构造成的绑定告警；`main.cpp` 已调整局部对象顺序。修复后的新暂存清单为 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/manifest.json`：**2250 个文件、190 个 PE、0 个未解析依赖**，隔离 FFmpeg／FFprobe 通过。配套 Windows 启动／关闭烟测 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-final-verified/manifest.json` 在 5 秒空闲后正常关闭，退出码 0，TypeError **0 条**；88 条 Windows 原生样式定制警告仍记录。该结果不是干净机安装，也不改变清单中的 `cleanMachinePassed:false`、`releaseLicenseApproved:false`。

R6 审核仍由用户本人完成；截至本记录 `reviews/` 尚无画面 CSV、声音 CSV 或进度 JSON。原生 150%／Narrator、自然素材人工签核、耳机／扬声器与校准显示器验收、真实五机位及长素材复杂工程、干净机和具资格负责人的发行许可审查仍未通过。任务 010–014 保持开放。

修复版结论由反向回归补强：以 SHA-256 `fe4a22798397700cdda99f0f2971473db63e2936a0787ad31cdfa6bf8c051c47` 标识的修复前程序在同一 5 秒空闲＋正常关闭条件下重现 1214 条 TypeError，修复版 SHA-256 `a831f7ad24f8b5ec022b6e1a6c12c83f895c271056dc96cd34d01497acd54c19` 为 0 条。旧版烟测清单见 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-old-build-regression-check/manifest.json`；此因果证据仅关闭启动／退出生命周期风险，不改变人工与外部待验项。


本轮再对修复版 SHA-256 `a831f7ad24f8b5ec022b6e1a6c12c83f895c271056dc96cd34d01497acd54c19` 执行 5 秒 Windows QPA 启停复验，5 个隐藏顶层窗口正常关闭，退出码 0、QML TypeError 0 条；报告 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-continuation-20261214/manifest.json`。该结果仍只覆盖开发主机暂存包。

为使用户能继续其负责的 R6 审核，最新复核包 `app/build/external-media/natural-review-pack-20261212-final-r6/` 已在 `http://127.0.0.1:8765/` 重新提供，页面返回 HTTP 200；服务仅绑定 127.0.0.1，审核导出保存在包内 `reviews/`。启动时导出目录为空，不构成已完成人工标注。

最新只读设备复核仍为 Windows 11 Home build 26100、两台 1920×1080／96 DPI 显示器；没有 Narrator 进程，实际声音设备试听未做。i7-13700F／16 核、Radeon RX550 等主机配置已记录；虽检测到 hypervisor，常见 Sandbox／VirtualBox／VMware／QEMU 管理器未在 PATH。Sandbox 可选功能状态因 PowerShell 查询需要管理员权限而保持未知，干净机测试未执行。R6 页面 HTTP 200，但审核导出仍为 0。观察文件：`app/build/external-media/rfc006-windows-and-review-observation-followup-20261214.json`。

本轮复查发现之前的 R6 loopback 服务已停止，因此重新以仅绑定 `127.0.0.1` 的方式启动服务，页面 HTTP 200／259129 字节，审核导出仍为 0。复核包来源清单摘要、当前进程和文件清单的机器证据保存为 `app/build/external-media/rfc006-natural-review-server-resumed-observation-20261214.json`；该状态快照不含审核标签，也不改变任何外部验收状态。

2026-12-14 当前代码快照的完整串行自动化已通过 **151/151、0 失败、0 未运行，1,898.43 秒**；完整 `ProjectUiTests` 为 **467/467、0 失败／跳过，640.37 秒**。证据见 `app/build/rfc006-recovery-serial-20261211/rfc006-full-ctest-current-20261214-after-runtime-fix.txt` 和 `project-ui-results.txt`。它证明本机测试范围，不改变 R6 人工质量、系统可访问性、实体设备、代表性复杂工程、干净机或发行许可条件状态。

R6 复核页资源冒烟进一步检查 **602 个** HTML／缩略图／声音和音画预览 URL，均返回有效资源；对 12 个 PCM WAV 和 12 个同步 A/V 预览文件重新核对大小及 SHA-256，**24/24 匹配、0 错误**。HTTP 请求与报告保存在 `app/build/external-media/rfc006-natural-review-server-smoke-20261214.json`。该项确认你审核时素材可读，不代表已有人完成标签；`reviews/` 仍待你导出。

2026-12-14 当前快照还定向复验独立媒体处理核心 **1/1、3.92 秒**与产品 `MediaProcessingWorkflow` **3/3、0 失败／跳过、3.381 秒**。它们检查批处理成功／失败隔离与修复重试、实际尺寸／方向／帧率／声道、裁切边界、拼接／合声／换轨、来源授权清单、原件保持及质量确认。此证据不替代目标发行机的编解码器部署／许可检查或每种外部格式兼容验证；TASK-R006-012／014 仍保持开放。完整日志见[任务台账](tasks.md)。

后续在同一恢复构建中另行执行七个产品 QML 工作流：效果／色键、声音自动化、媒体处理、多机位、序列编辑器、制作状态及成片导出，共 **66/66（含套件初始化／清理）、0 失败／跳过**；逐项日志见[任务台账](tasks.md)。此组本机 offscreen 自动化补强 UI／控制器集成，不替代实际 Windows 150%／Narrator、校准显示／声音设备、R6 审核或真实五机位长素材性能。

## 2026-12-14 跨帧自然色键参数实验

将候选评分阈值／软边宽度用两张静帧和连续运动帧 60–66 拟合，再对 source 00040 和运动帧 67–70 留出复验。产品风格 RGB 距离基线留出软边 alpha MAE 为 **0.462577**；sRGB RGB 距离、绿分量优势、对手色距离和色度距离候选分别为 **0.466658、0.473703、0.466424、0.463483**，均未改善软边。对手色候选的人物 ROI MAE 由 **0.091847** 降至 **0.089784**、强绿区不透明比例由 **0.060380** 降至 **0.026026**，但软边误差仍增加 **0.003847**。四类参数拟合没有找到可同时改善这些维度的方案，因此未替换产品算法。

两次独立运行的报告 SHA-256 相同（`20F167CE9B6DA45272E1E99AFB4125A71BBF0DD81FE224DCB7AC57FA273DF290`），详见任务台账和 `app/build/external-media/mango-shot-04_1a/chromakey-crossframe-20261214.json`。该留出来自同一个镜头和照明，且每帧重采关键色；它不证明跨镜头或产品固定关键色表现。结果只能作为参数选择证据，不能替代自然画面质量阈值、独立镜头或合成审核人的逐帧签核；TASK-R006-010／AC-EDIT-020 仍开放。

### 2026-12-14：隔离 Windows 验收环境能力复查

再次检查 Windows Sandbox／虚拟机可用性：`WindowsSandbox.exe` 不存在于系统目录，`vmcompute` 服务正在运行；查询 `Containers-DisposableClientVM` 功能状态需要管理员提升权限，本机未取得该可选功能的真实启用状态。`wsl --list --quiet` 只列出 `docker-desktop` 内部发行版，不能承载干净 Windows 安装测试；Windows Sandbox、VirtualBox、VMware 与 QEMU 管理工具也未找到。只读证据 `app/build/external-media/rfc006-clean-environment-capability-observation-20261214.json` 明确将功能状态保留为 unknown、安装验收保留为未执行。本机候选包在开发主机上的暂存启动结果不能替代干净 Windows 部署；此门槛仍须在具备权限和有效 Windows VM／实体机的环境完成。
