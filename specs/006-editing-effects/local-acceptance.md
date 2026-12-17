---
title: RFC-006 本机验收证据索引
doc_id: LOCAL-R006
rfc_id: RFC-006
version: 0.5-draft
date_created: 2026-12-10
last_updated: 2026-12-17
status: verifying
---

# RFC-006 本机验收证据索引

2026-12-17 已恢复同一来源的自然素材审核包并修复音画窗口错配；当前产品自然素材专项 **3/3**、Python **12/12**、浏览器 5 组回归及全部 602 个资源检查通过。当前人工入口、恢复命令及已归档证据见[恢复记录](recovery-20261217.md)。真人标签和任务 010–014 仍未完成；下文全量 CTest／QML 数值保留其原有快照日期，不作本轮全量复跑。

此表逐项索引 32 个 AC 的可重复本机检查，不代替 [规范](spec.md) 的完整验收，也不代替 [人工记录](manual-acceptance.md)。最终人工／外部条件集中在 [外部验收表](external-acceptance.md)。恢复构建全部默认目标 **751/751**、完整 CTest 基线 **150/150**、完整 QML 基线 **465/465** 均通过；其后混音版本 A/B 和画面空隙 UI 断言加入后，完整 `ProjectUiTests` 再通过 **467/467**。2026-12-12 当前工作区的 `SequencePreviewTests` CTest **1/1、148.34 秒**通过，覆盖可见轨道画面空隙并集、缺失／大小变化媒体提示及逐帧定位；缺失媒体 QML 回跳测试已在上述 467/467 中通过。完整 CTest 基线早于后续局部修改，相关目标已分别复跑。自然 8／10-bit 绿幕实材专项也有单独记录。当前 Windows 原生 100% 显示设置下序列编辑实体窗口 **20/20**、效果窗口 **14/14**通过。自然素材质量、声音听感、误报率、原生 150%／读屏设备、发行环境和人工 AC 签核仍未通过，因此 010–014 继续开放。

2026-12-14 撤回临时 QML 根属性试验后的 `ProjectUiTests` 为 **467/467、0 失败／跳过，627.39 秒**；这不是本轮完整 CTest 重跑。随后定位并修复产品入口 QML 绑定在关闭期间的生命周期告警：当前暂存包 **2250 文件、190 PE、0 缺失依赖**，隔离 FFmpeg／FFprobe 通过；Windows QPA 启动 5 秒并正常关闭，**0 条 QML TypeError**。详细时序与复验见下方最新记录。仍有 88 条 Qt Windows 原生样式不支持自定义控件外观的警告；自然素材、声音、屏幕／读屏、干净机与许可人工条件仍未通过。

随后当前源码快照的完整串行 CTest **151/151、0 失败、0 未运行，1,898.43 秒**通过；最后的 `ProjectUiTests` **467/467、0 失败／跳过，640.37 秒**。日志为 `app/build/rfc006-recovery-serial-20261211/rfc006-full-ctest-current-20261214-after-runtime-fix.txt` 和 `project-ui-results.txt`。

以下暂存快照与探针记录的是关闭生命周期根因定位前的诊断过程，曾观察到 1214 条 TypeError／521 个位置，也曾无法确认错误发生时段；它们是有效历史证据，不再代表当前构建状态。最终因果复现与修复结果见下方“QML 关闭生命周期告警修复”。

### 2026-12-14：QML 关闭生命周期告警修复

先前 1214 条 `TypeError` 的时序用 Python 子进程逐行读取管道重新核验：空闲 5 秒为 **0 条**；发送正常 `WM_CLOSE` 后，**1214 条／521 个不同位置**集中在约 98 ms 内出现，进程退出码 0。根因是 `QQmlApplicationEngine` 声明在控制器之前，C++ 逆序析构会先销毁上下文控制器、再清理仍绑定这些对象的 QML 根对象。已将引擎构造移到所有控制器之后，使引擎和图像提供器先于其服务对象销毁。

新增 [Windows 暂存包启动／关闭烟测器](../../app/prototypes/rfc006-natural-media-review/smoke-runtime-startup.py)，使用隐藏 Windows QPA 窗口、独立用户目录、逐行 stderr 采集及 `WM_CLOSE`，输出日志和机器可读清单。当前构建重做静态暂存审计 **2250 文件、190 PE、0 个未解析依赖、1,337,683,777 字节**，隔离 FFmpeg／FFprobe 通过；新烟测运行 5 秒，5 个顶层窗口均未显示，正常关闭码 **0**，关闭前及关闭后 QML TypeError 均为 **0**。最终清单与原始日志位于 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-final-verified/`；88 条 Windows 原生样式定制警告仍在。针对关闭取消和嵌套声音检查的 `AudioSignalWorkflow` **4/4、0 失败／跳过，5.656 秒**通过，日志为同一构建目录的 `audio-signal-targeted.txt`。烟测清单继续将 `cleanMachinePassed` 和 `releaseLicenseApproved` 保持为 false。

这修复并验证了本机产品入口的 QML 退出生命周期；不将其扩大为任务 010–014 或 RFC-006 通过。R6 人工审核导出仍待用户提供；自然合成质量、原生 150%／Narrator、真实设备听感／显示、复杂五路长素材性能、干净机和发行许可条件仍未签核。

为验证烟测器能捕获回归，又用同一脚本运行修复前暂存程序 SHA-256 `fe4a22798397700cdda99f0f2971473db63e2936a0787ad31cdfa6bf8c051c47`：空闲 5 秒仍为 0 条错误，正常 `WM_CLOSE` 后重现 **1214 条 TypeError／521 个位置**，退出码 0，烟测按预期报告失败。修复版 SHA-256 `a831f7ad24f8b5ec022b6e1a6c12c83f895c271056dc96cd34d01497acd54c19` 在同条件下为 0 条，报告通过。旧版反向回归记录在 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-old-build-regression-check/manifest.json` 与 `startup.log`。

完整串行 CTest 已在本次源码快照完成：**151/151、0 失败、0 未运行，1,898.43 秒**；其中 `ProjectUiTests` **467/467、0 失败／跳过，640.37 秒**。日志见 `app/build/rfc006-recovery-serial-20261211/rfc006-full-ctest-current-20261214-after-runtime-fix.txt` 与同目录 `project-ui-results.txt`。 同一快照另行定向复验 `MediaProcessingTests` **1/1、3.92 秒**及 `MediaProcessingWorkflow` **3/3、0 失败／跳过，3.381 秒**；覆盖转换／批处理、失败隔离与重试、质量确认及输出原件保护，详细日志见[任务台账](tasks.md)。

本轮对相同修复版 SHA-256 再执行一次 5 秒 Windows QPA 启停复验：仍观察到 5 个隐藏顶层窗口，正常关闭码 0，关闭前后 **0 条 QML TypeError**，88 条原生样式定制警告保持不变。新清单与日志为 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-continuation-20261214/manifest.json`、`startup.log`；它仍是开发主机暂存包测试。

## 版本与证据

工作区基于当前 Git HEAD，并包含 [任务台账](tasks.md) 所述未提交修正。字幕确认窗口修正后的最终全量默认目标 **751/751** 构建、完整 CTest **150/150** 和初始 `ProjectUiTests` **465/465** 记录于 `app/build/external-media/rfc006-recovery-build-complete-targets-20261211.txt`、`rfc006-post-escape-fix-full-ctest-20261211.txt` 和 `app/build/rfc006-recovery-serial-20261211/project-ui-results.txt`。该 QML-only 修正后首次 CTest 检查发现部分生成程序缺失，故先重建并核验所有 150 项均有可执行文件，再完成上述有效全量运行。随后最小窗口 QML 修正后的完整 QML **465/465、638.75 秒**记录于 `app/build/rfc006-project-ui-after-min-window-test-fix-20261211.txt`。本轮新增混音 A/B 场景后，完整 QML **467/467、585.940 秒**通过，日志为 `app/build/rfc006-recovery-serial-20261211/audio-ab-full-project-ui.txt`；底层声音自动化两个 CTest **2/2、0.60 秒**见同目录 `audio-ab-core-ctest.txt`；定向声音自动化 **8/8、13.368 秒**及完整成片导出 **10/10、53.191 秒**分别见 `audio-automation-ab-final.txt`、`sequence-export-regression-final.txt`。全量 150 项 CTest 的 150/150 结果早于这些 QML 测试改动。当前 Windows 原生 100% DPI 实体窗口序列编辑 **20/20**、效果 **14/14**，分别记录在 `app/build/rfc006-windows-native-system-100-minimum-window-20261211.txt`、`rfc006-windows-native-system-100-effects-20261211.txt`；只读显示器／设备观察为 `app/build/external-media/rfc006-windows-native-display-observation-20261211.json`。2026-12-11 的自然绿幕 8／10-bit 产品链路是额外 opt-in 专项，不计入完整 QML 数量。

表中 `tst_*.qml` 均位于 [产品界面测试目录](../../app/tests/qml/)，通过实际产品窗口／控制器执行；它们包含合成媒体夹具，不等于自然素材、设备听感或人工质量签核。下面只描述断言覆盖的行为，未执行的内容仍未知。

## 逐项范围

| AC-EDIT | 本机可重复行为及主要界面证据 | 本机证据之外的条件 |
|---|---|---|
| 001 | `tst_sequenceassembly.qml`、`tst_sequencecut.qml`、`tst_sequencemove.qml`：组合、拆分、拼接、移动及保存，原件不改 | 014 的整工作流人工签核 |
| 002 | `tst_sequenceaudioautomation.qml`、`tst_soundmixpreview.qml`：多轨混音、平衡、淡变、旁路及声音报告 | 耳机／扬声器听感、自然对白掩蔽 |
| 003 | `tst_sequencevideoeffects.qml`、`tst_sequencegraphics.qml`：背景／色键／效果、字幕图形轨叠放，独立关闭 | 自然绿幕边缘与创作质量 |
| 004 | `tst_sequenceformat.qml`、`tst_sequencehistory.qml`：横竖版本画幅独立，旧版不变 | 人工确认完整作品的布局 |
| 005 | `tst_mediaprocessing.qml`：批处理单项失败隔离、成功项保留、取消不发布半成品 | 实际发行编解码环境 |
| 006 | `tst_sequenceeditor.qml`、`SequencePreviewTests`：静态字幕框／图形遮挡及已确认同步组结构偏移定位、编辑回跳；同步检测说明受限，不主张声学相关或口型检测 | 自然口型／声学同步、字形可读性及误报率 |
| 007 | `tst_mediasupport.qml`、`tst_mediaprocessing.qml`、`tst_sequenceexport.qml`：独占新输出、不覆盖已有文件、原件摘要保持 | 人工核对最终交付文件管理流程 |
| 008 | `tst_sequencehistory.qml`：镜头／声音／字幕／效果差异、历史恢复、重开 | 014 的整工作流人工签核 |
| 009 | `tst_sequencepositions.qml`、`tst_sequencecut.qml`：准确帧边界、确认及撤销 | 014 的整工作流人工签核 |
| 010 | `tst_sequencesync.qml`、`tst_sequencemulticam.qml`：声音基准、分段选机位及同步结构检查，源不变 | 实际多机位自然声画同步试听 |
| 011 | `tst_sequencevideoeffects.qml`、`tst_sequenceaudioautomation.qml`：关键点增删、插值、中间时刻及其他片段不变 | 自然画面／设备上的连续观感 |
| 012 | `tst_sequencemotion.qml`、`tst_sequencevideoeffects.qml`：跟踪丢失、局部修偏、复杂轮廓／逐帧遮罩、前后比较 | 自然手持／运镜及细边缘人工质量 |
| 013 | `tst_mediasupport.qml`、`tst_sequencevideoeffects.qml`：实际色彩属性、不匹配说明及转换 | 校准 SDR／HDR 显示设备观感 |
| 014 | `tst_videoproxy.qml`、`tst_sequenceexport.qml`：4K 来源缩放、代理身份／失效／重连、原件回切及输出来源对应 | 大规模实机交互性能、发行输出复核 |
| 015 | `tst_mediaprocessing.qml`、`tst_sequenceexport.qml`：输出尺寸／帧率／声道、限制说明、拒绝不可行条件 | 最终发行编码器许可和设备兼容 |
| 016 | `tst_sequencefineedit.qml`：涟漪／滚动／滑移／滑动影响预览、确认及撤销 | 014 的整工作流人工签核 |
| 017 | `tst_sequencemulticam.qml`：五路真实解码夹具同时预览、分段机位及声音关系；另有同源电影五视图压力流程 | 五路独立自然摄影原件的综合性能／试听 |
| 018 | `tst_sequencevideoeffects.qml`、`tst_sequenceexport.qml`：HLG／PQ 转 SDR 的独立像素及输出完整解码、Rec.709 标签 | 目标显示器高光、肤色、黑位观感 |
| 019 | `tst_sequencevideoeffects.qml`：至少两种波形／直方图视图与定位帧同步、修订变化及暂停稳定 | 显示设备上的分析与画面人工判断 |
| 020 | `tst_sequencevideoeffects.qml`：取色区域、边缘、透明／合成预览、关闭恢复；`tst_naturalgreenscreen.qml`：自然 8-bit H.264 与 10-bit FFV1 YUV420 各三帧产品链路，以及 source 60–70 连续 11 帧产品预览，断言实际位深、取色、保存和可见背景／主体 | 自然发丝／半透明／运动模糊逐帧签核，连续镜头仍有明显残绿，当前软边误差明显 |
| 021 | `tst_sequencevideoeffects.qml`：遮罩和效果强度的两端／中间帧，插值与修改 | 自然素材连续观感 |
| 022 | `tst_mediasupport.qml`：未知色彩／时间属性明确未知，限制／不支持不冒充完整支持 | 发行环境中的更多外部格式 |
| 023 | `tst_sequenceannotations.qml`、`tst_sequenceproduction.qml`：标记、待办、版本切换定位且不修改片段 | 014 的整工作流人工签核 |
| 024 | `tst_sequencevideoeffects.qml`、`tst_sequencevideotransitions.qml`：位置／缩放／透明／转场组合的独立启停与恢复 | 自然画面质量 |
| 025 | `tst_sequencelocks.qml`、`tst_sequencefineedit.qml`：跨轨操作锁定保护、未应用范围提示 | 014 的整工作流人工签核 |
| 026 | `tst_sequenceaudioautomation.qml`、`tst_sequenceeditor.qml`、`tst_sequenceexport.qml`：同步、均衡／频谱降噪／限幅／侧链、单项旁路和原件比较；A/B 版本分别导出完整 PCM WAV，核对 −12 dB 差异、A 版本导出前后 SHA-256 不变及来源清单；PCM 定量回归 | 自然对白处理前后、对白掩蔽／清晰度、耳机／扬声器听感 |
| 027 | `tst_sequenceeditor.qml`、`tst_sequenceproduction.qml`、`SequencePreviewTests`：近黑帧与 `picture_gap` 时间线空隙分开报告；按所有可见画面轨道的片段覆盖并集定位空隙，两侧最近可见片段可回跳；检查缺失／大小变化画面和声音源并提供编辑入口；另含静音、版本工作台重开及在重开清单上忽略／关闭／重新打开已保存提示。授权电影 12 个分布式窗口／576 帧专项报告重复画面及运动模糊风险区间，R6 提供逐帧／声音人工标注与样本限定审计工具 | 抽样仅占影片 3.269%，尚无人工真值标注；不能估计误报率／漏报率或证明画面质量；未检查区间仍未知 |
| 028 | `tst_sequencepositions.qml`：29.97 DF 帧位置、跳过编号拒绝、逐帧边界；核心 TimecodeTests | 014 的整工作流人工签核 |
| 029 | `tst_mediasupport.qml`、`tst_mediaprocessing.qml`：有限支持事前说明／明确确认、已有结果和源不改 | 逐种外部格式及发行环境 |
| 030 | `tst_mediasupport.qml`、`tst_sequenceformat.qml`：用户可查格式／单素材／工程规模／尺寸／帧率／色彩／时长／轨道支持状态；未知不称支持 | 工程总素材容量及接近上限的性能仍待确认 |
| 031 | `tst_mediasupport.qml`、`tst_sequenceexport.qml`：不支持项拦截、具体原因、其余可处理项保留 | 发行环境中更多输入／硬件 |
| 032 | `tst_mediasupport.qml`、`tst_sequenceexport.qml`：关键未知字段不进入已核验处理／最终输出 | 不能用显式审阅解释替代原片母版色彩确认 |

## 本轮结论

本机自动化当前恢复快照结果：修正后全部默认目标构建 **751/751**，完整 CTest **150/150、0 失败**。完整 QML 基线为 **465/465**；随后新增独立混音版本端到端 A/B PCM WAV 导出场景后，完整 `ProjectUiTests` **467/467、0 失败／跳过、585940 ms**，定向声音自动化 **8/8**、成片导出 **10/10** 通过。此前构建缓存暂时缺失及测试程序缺失时的历史中断均保留，最终结论使用补齐目标后的有效全量结果。剪辑关闭／重开／预览专项 Qt scale 1 与 1.5 各 **20/20**，效果专项各 **14/14**；自然绿幕 8／10-bit 独立 Windows QPA 专项 **5/5、0 失败／跳过**，均有独立日志。随后在当前 Windows 两台显示器原生 100% 设置（各 96 DPI）且未设置 `QT_SCALE_FACTOR` 时，`SequenceEditorWorkflow` **20/20、0 失败／跳过、125543 ms**及 `SequenceVideoEffectsWorkflow` **14/14、0 失败／跳过、29323 ms**通过；调整后的测试在产品最小窗口 900×620 下核对键盘与焦点可见性，不再尝试低于窗口最小值的 800×600。自然长片第六轮代理压力流程另见任务台账，报告代理窗口末帧跳过 1 帧及准备耗时；这些本机通过结果不等于质量／性能／人工验收通过。

保留先前固定资产缺失期间的失败与中断记录，不能将它们算作通过；它们已经由恢复后的构建、CTest、完整 QML 和专项运行重新验证。恢复后的完整 QML 在最小窗口修改后通过 **465/465**；本轮混音版本 A/B 及 WAV 检查器扩展后，重新运行的 `ProjectUiTests` **467/467**通过。当前两台屏幕原生 100% 的实体窗口工作流通过 **20/20**；系统未提供当前原生 150% 条件。Narrator 实际朗读、显示器色彩观感及物理耳机／扬声器仍未执行。

当前本机尚未通过的范围不再是固定构建或基础产品回归，主要是自然素材与设备的人工结果、自然运动素材误报率、真实平台可访问性、五台独立摄影机同时工作的性能、干净 Windows 安装和发行许可签核。第六轮长片压力仅使用同一授权影片五个视图，不能代替五台独立相机。开发主机上的静态运行库审计不能代替干净机安装或许可审查；无提示也不能替代人工质量判断。逐项未决条件和所需记录见[外部验收表](external-acceptance.md)。

当前产品运行库隔离审计已针对缺失原件定位修正后的 Windows 产品重做：**2156 个文件、190 个 PE、0 个未解析依赖、1,336,222,054 字节**，暂存 FFmpeg／FFprobe 在隔离 PATH 下可启动。清单为 `app/build/rfc006-runtime-review-after-missing-media-final-20261211/manifest.json`，FFmpeg 完整配置为同目录 `ffmpeg-buildconf.txt`。清单仍标记 `cleanMachinePassed:false`、`releaseLicenseApproved:false`；此结果不代表干净机或发行许可验收通过，组件义务与最终审核仍见[外部验收表](external-acceptance.md)。

自然绿幕产品窗口专项在修正弹窗内 `ScrollView` 图像定位后再次通过 **5/5**，并以明确 3 px 羽化设置完成 8／10-bit 及连续 11 帧预览和有效像素采样。结果和限制见[任务台账](tasks.md)；自动化确认可执行路径，不签核自然边缘质量。

### 2026-12-11：缺失素材计划与编辑回跳（本机自动化）

`SequencePreviewTests` CTest **1/1、148.38 秒**通过：在测试专用作品副本中分别删除画面／声音原件、缩小一字节再检查，计划正确保留可检查状态和目标片段、轨道、媒体类型及序列帧，并区分缺失与大小变化；声音片段从第 5 帧定位后恢复帧 0，所有测试副本均已恢复。`SequenceEditorWorkflow` QML **19/19 函数通过、0 失败／跳过，128339 ms**，含初始化／清理为 **21/21**；另有新增 UI 单项复验 **3/3**。界面回归确认可关闭预览后定位目标轨道、片段和帧，并可从同一提示打开正确片段编辑窗。最终证据：`app/build/rfc006-recovery-serial-20261211/rfc006-sequence-preview-missing-media-ctest-final-20261211.txt`、`rfc006-missing-media-preview-test-build-20261211.txt`、`sequence-editor-missing-media-workflow.txt`、`missing-media-ui-test-final.txt`。最初一次 UI 测试发现多轨共用标线名称导致测试探针取错对象，修正为按轨道唯一命名后复验通过；失败输出保留在 `missing-media-ui-test.txt`。

正式产品与测试目标使用恢复后的固定依赖构建目录。序列预览核心测试和 ProjectUiTests 编译／链接成功；三个受影响 QML 源完成缓存编译，Windows `SceneForge.exe` 及固定 FFmpeg CLI 打包目标 **14/14** 成功。此自动化结果不等于缺失原件修复、自然素材质量／误报签核或设备验收；TASK-R006-010–014 与 RFC-006 仍开放。

2026-12-11 补充：版本问题工作台重开后的提示状态操作已修正并在当前恢复快照完整 `ProjectUiTests` **467/467、0 失败／跳过，624171 ms**复测通过。全默认目标串行构建 **24/24**成功，完整 CTest **150/150、0 失败，1826.87 秒**通过；对应日志和逐项结果见[任务台账](tasks.md)。此修改恢复已保存的版本／修订提示处理，不构成自然误报率或人工视听验收。

### 2026-12-12 当前工作区定向复核

当前 `SequencePreviewTests` CTest 再运行 **1/1、148.34 秒、0 失败**，日志为 `app/build/external-media/rfc006-current-sequence-preview-ctest-20261212.txt`。本次实际媒体测试包含画面空隙与多可见轨覆盖、代理与原件回切、媒体缺失／大小变化提示规划及完整播放／取消／恢复；`ProjectUiTests` 的当前完整结果 **467/467、0 失败／跳过**包含缺失媒体定位并打开正确片段编辑窗。新增 R6 复核包、来源固定审计与 Edge 媒体解码记录见[外部验收表](external-acceptance.md)。这些本机检查不改变任务状态：仍缺授权审核人的画面／声音标签、自然质量结论、设备和发行条件。

### 2026-12-12 多机位独立输入复核

当前恢复构建下 `SequenceMulticamRenderTests` **1/1、160.93 秒、0 失败**；CTest 记录 `app/build/rfc006-recovery-serial-20261211/rfc006-multicam-render-current-ctest-20261212.txt`。内部结果包括两组各五个不同解码输入、帧率／原生像素／输出格对照、逐声道 PCM 同步、缓存隔离、取消、源变化拒绝及代理核验。产品窗口 `tst_sequencemulticam.qml` 在 Windows QPA、Qt scale 1.5 下 **6/6、0 失败／跳过，36.930 秒**通过，日志为 `app/build/rfc006-recovery-serial-20261211/rfc006-multicam-current-qpa-150-20261212.txt`。夹具生成逻辑见 `app/tests/videofixture.cpp`，五个输入拥有不同图案与逐帧运动；十分钟压力工作流仍是同一授权电影的五个视图。此证据补强 AC-EDIT-017 的本机自动化，不等同于五台自然摄影机、UHD 长片性能或物理设备／真实系统缩放验收。

随后为该 QML 工作流增加预览 `Image.Ready`、五个机位格及一个输出格都位于图像边界内、仅五个机位可选择的界面断言；修订后的同一专项 **6/6、0 失败／跳过，36.778 秒**通过。最终记录 `app/build/rfc006-recovery-serial-20261211/rfc006-multicam-viewport-assertions-20261212.txt`。这些是图像加载和版面几何检查，不代表自然摄像机质量或外部设备验收。

2026-12-12 新增色键评分函数的单镜头离线比较：7 个模型、1 张拟合帧、2 张邻近留出帧，所有 RGBA64 来源摘要与重复运行 JSON 均校验一致。没有候选同时改善主体与软边误差，因此没有改变产品算法；可复现结果及其限制见[任务台账](tasks.md)与[外部验收表](external-acceptance.md)。该实验不是产品质量验收，TASK-R006-010–014 仍保持开放。

随后用同组评分拟合候选 matte 混合，并以同一镜头的 11 帧运动素材和两张静帧留出样本评估；来源摘要／长度检查通过，10 个时序帧对与指标均为有限值，独立复跑 JSON 字节一致。混合结果只带来有限指标改善，没有跨素材或人工签核证据，不接入正式产品；详细精确结果见[任务台账](tasks.md)和[外部验收表](external-acceptance.md)。

## 2026-12-12 UHD 多机位短时合成冒烟

当前固定恢复构建的独立 `SequenceMulticamUhdRenderSmokeTests` **1/1、15.72 秒**通过；五个不同的 3840×2160／25 fps／4 帧 FFV1 合成输入共 **8,020,630 字节**，产品同步与多机位渲染输出 1920×1080 四帧。测试中准备耗时 **5,734 ms**、渲染及读取耗时 **141 ms**，五路画面和选定输出格像素均通过。随后完整 `SequenceMulticamRenderTests` **1/1、175.45 秒**通过，并包含相同 UHD 项；日志分别为 `app/build/rfc006-recovery-serial-20261211/rfc006-multicam-uhd-smoke-current-ctest-20261212.txt` 与 `app/build/rfc006-recovery-serial-20261211/rfc006-multicam-render-uhd-current-ctest-20261212.txt`。

本项只证明四帧合成 UHD 输入下的当前机解码／缩放／网格输出路径；不能外推到 UHD 长片、实际五台相机、复杂效果工程、掉帧／温度／GPU 长时负载、真实显示设备或最终人工验收。更完整的 014 需求仍待实机与代表性素材执行。

## 2026-12-12 当前快照全量回归

当前恢复构建串行完整 CTest **151/151、0 失败、1,878.63 秒**通过；独立完整界面用例 `ProjectUiTests` **617.18 秒**通过。该 CTest 快照同时包含普通多机位和新 UHD 冒烟测试，最终日志为 `app/build/rfc006-recovery-serial-20261211/rfc006-full-ctest-current-20261212.txt`。这组自动化不改变自然素材、真实设备、实际系统缩放／读屏、干净机和发行许可等外部验收状态。

R6 审计器当前源码下的 Python 合成测试另外 **6/6、0.093 秒**通过，日志 `app/build/external-media/rfc006-natural-review-audit-unittest-current-20261212.txt`；仅验证审核文件校验逻辑，不包含人工标注或听感结论。

2026-12-14 重新检查外部设备与本机复核服务器：两台屏幕仍各为 1920×1080、96 DPI／100%；Narrator 未运行；音频仅枚举到 Realtek／AMD 输出。较早记录中的 R6 服务绑定 `127.0.0.1:8768` 并返回 HTTP 200；机器观察保存在 `app/build/external-media/rfc006-windows-and-review-observation-20261214.json`，不替代显示／声音人工验收。后续审核页已恢复至 `127.0.0.1:8765`，当前页面 HTTP 200，包内 `reviews/` 仍为空。

同一修复版暂存程序再次经 Windows QPA 空闲 5 秒并正常关闭：5 个顶层窗口均隐藏，退出码 0，关闭前后 **0 条 QML TypeError**；88 条 Windows 原生样式定制警告仍在。清单与日志为 `app/build/rfc006-runtime-review-shutdown-order-fix-20261214/app-startup-smoke-continuation-20261214/manifest.json`、`startup.log`。该结果仅覆盖开发主机暂存包。

2026-12-14 又从当前恢复构建新建发行候选暂存目录 `app/build/rfc006-runtime-review-candidate-current-20261214/`。静态 PE 依赖闭包 **2250 文件／190 PE／0 缺失**、总计 **1,337,683,777 字节**；隔离 PATH 下 FFmpeg／FFprobe 启动通过。包内有 42 个许可／通知文件，共 7,886,855 字节。对这份新包进行 5 秒 Windows QPA 启停后，5 个窗口均隐藏、正常退出码 0、QML TypeError 0 条，88 条原生样式警告仍保留。逐文件摘要、组件配置及启动记录见候选目录；此本机暂存与 CLI 验证不代表干净 Windows 安装或许可审批。

自然绿幕算法另有跨帧参数留出实验：9 帧拟合、5 帧留出；四个候选都未改善产品风格基线的留出软边 alpha MAE。对手色距离只在人物 ROI 与残绿比例上改善，软边仍退化，因此没有产品算法改动。脚本、精确指标及同哈希复跑记录见[任务台账](tasks.md)、[外部验收表](external-acceptance.md)与 [R6 复核工具说明](../../app/prototypes/rfc006-natural-media-review/README.md)。这些样本属于同一镜头，仍不构成自然素材质量通过。

同一恢复构建下再将 `ProjectUiTests.exe` 分别指向七个相关 QML 文件运行：效果／色键 **14/14**、声音自动化 **8/8**、媒体处理 **3/3**、多机位 **6/6**、序列编辑器 **21/21**、制作状态 **4/4**、成片导出 **10/10**，合计 **66/66（含初始化／清理），0 失败／跳过**。逐项日志位于 `app/build/rfc006-recovery-serial-20261211/`，对应名称见[任务台账](tasks.md)。这组 QML offscreen 结果验证本机产品窗口／控制器链路，不替代 Narrator、实际 Windows 缩放、物理听感／显示或自然素材判断；完整 010–014 验收仍开放。

## 2026-12-14 未关闭任务核心路径专项复验

恢复构建目录当前串行 CTest 针对性复跑与 010–014 有关的七个目标：`MediaProcessingTests`、`SequenceMulticamRenderTests`、`SequencePreviewTests`、`SequenceEngineAudioTests`、`ChromaKeyFrameTests`、`SequenceChromaKeyTests` 和 `SequenceChromaKeyStorageTests`，**7/7、0 失败，495.43 秒**通过；日志为 `app/build/rfc006-recovery-serial-20261211/rfc006-open-task-core-focused-20261214.txt`。该批覆盖本机媒体处理、多机位渲染、序列预览／问题定位、音频引擎、色键处理与持久化核心；合成夹具结果不替代人工素材、设备或发行环境验收，任务 010–014 仍开放。

本机补充核验未发现可用的 Windows Sandbox／虚拟机管理器，Sandbox 功能状态因读取需管理员提升权限而保持未知；不能在当前主机上完成干净 Windows 安装。R6 权威审核页资源可读且回环 HTTP 200，但最新复查时 `reviews/` 仍为空。状态及检查到的路径保存在 `app/build/external-media/rfc006-current-external-gates-recheck-20261214.json`。本项只记录验收依赖，不把缺少条件写成通过。

另以当前 RFC 规范复核追踪完整性：68 条需求均映射至 32 条验收标准，32 条 AC 都出现在本机验收矩阵；矩阵引用的 24 个 QML 源和 9 个 CTest 名称均存在／已注册。读取现有验证记录摘要确认完整 CTest 151/151、开放任务核心 7/7、相关 QML 66/66；详见 `app/build/external-media/rfc006-completion-coverage-audit-current-20261214.json`。这是追踪和记录完整性检查，不能替代矩阵中列出的人工及外部验收。
