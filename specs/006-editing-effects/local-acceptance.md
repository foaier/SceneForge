---
title: RFC-006 本机验收证据索引
doc_id: LOCAL-R006
rfc_id: RFC-006
version: 0.1-draft
date_created: 2026-12-10
last_updated: 2026-12-10
status: verifying
---

# RFC-006 本机验收证据索引

此表逐项索引 32 个 AC 的可重复本机检查，不代替 [规范](spec.md) 的完整验收，也不代替 [人工记录](manual-acceptance.md)。最终人工／外部条件集中在 [外部验收表](external-acceptance.md)。本机验收尚未通过：本轮 Windows／代理修复专项曾通过，但最终 QML 复测运行期间构建缓存与媒体工作进程目录从 `app/build/` 消失，产生的专项日志亦未保留；因此缺少可复核的单一最终二进制／日志快照。任务 010–014 仍开放。

## 版本与证据

工作区基于当前 Git HEAD，并包含 [任务台账](tasks.md) 所述未提交修正。完整基线为 `app/build/rfc006-audio-review-full-build-serial-20261210.txt` 的 118/118 构建，以及 `rfc006-audio-review-full-ctest-20261210.txt` 与 `rfc006-sequence-assembly-ctest-20261210.txt` 合并的 150/150 CTest；必须保留首次 0 字节生成物未启动的记录。完整 QML 基线为 465/465、offscreen。后续修正以本轮构建、专项和 Windows 回归单独覆盖，不能声称这是当前所有改动的一次全量 CTest。

表中 `tst_*.qml` 均位于 [产品界面测试目录](../../app/tests/qml/)，通过实际产品窗口／控制器执行；它们包含合成媒体夹具，不等于自然素材、设备听感或人工质量签核。下面只描述断言覆盖的行为，未执行的内容仍未知。

## 逐项范围

| AC-EDIT | 本机可重复行为及主要界面证据 | 本机证据之外的条件 |
|---|---|---|
| 001 | `tst_sequenceassembly.qml`、`tst_sequencecut.qml`、`tst_sequencemove.qml`：组合、拆分、拼接、移动及保存，原件不改 | 014 的整工作流人工签核 |
| 002 | `tst_sequenceaudioautomation.qml`、`tst_soundmixpreview.qml`：多轨混音、平衡、淡变、旁路及声音报告 | 耳机／扬声器听感、自然对白掩蔽 |
| 003 | `tst_sequencevideoeffects.qml`、`tst_sequencegraphics.qml`：背景／色键／效果、字幕图形轨叠放，独立关闭 | 自然绿幕边缘与创作质量 |
| 004 | `tst_sequenceformat.qml`、`tst_sequencehistory.qml`：横竖版本画幅独立，旧版不变 | 人工确认完整作品的布局 |
| 005 | `tst_mediaprocessing.qml`：批处理单项失败隔离、成功项保留、取消不发布半成品 | 实际发行编解码环境 |
| 006 | `tst_sequenceeditor.qml`：静态字幕框／图形遮挡及已确认同步组结构偏移定位、编辑回跳 | 自然口型／声学同步、字形可读性及误报率 |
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
| 020 | `tst_sequencevideoeffects.qml`：取色区域、边缘、透明／合成预览、关闭恢复；自然现场帧另有正式内核对独立 alpha 指标 | 自然发丝／半透明／运动模糊逐帧签核，当前软边误差明显 |
| 021 | `tst_sequencevideoeffects.qml`：遮罩和效果强度的两端／中间帧，插值与修改 | 自然素材连续观感 |
| 022 | `tst_mediasupport.qml`：未知色彩／时间属性明确未知，限制／不支持不冒充完整支持 | 发行环境中的更多外部格式 |
| 023 | `tst_sequenceannotations.qml`、`tst_sequenceproduction.qml`：标记、待办、版本切换定位且不修改片段 | 014 的整工作流人工签核 |
| 024 | `tst_sequencevideoeffects.qml`、`tst_sequencevideotransitions.qml`：位置／缩放／透明／转场组合的独立启停与恢复 | 自然画面质量 |
| 025 | `tst_sequencelocks.qml`、`tst_sequencefineedit.qml`：跨轨操作锁定保护、未应用范围提示 | 014 的整工作流人工签核 |
| 026 | `tst_sequenceaudioautomation.qml`、`tst_sequenceeditor.qml`：同步、均衡／频谱降噪／限幅／侧链、单项旁路和原件比较；PCM 定量回归 | 自然对白处理前后、耳机／扬声器听感 |
| 027 | `tst_sequenceeditor.qml`、`tst_sequenceproduction.qml`：黑帧、静音、缺失源／空隙的时间与轨道定位、编辑回跳及版本工作台重开 | 自然素材误报率；未检查时段仍未知 |
| 028 | `tst_sequencepositions.qml`：29.97 DF 帧位置、跳过编号拒绝、逐帧边界；核心 TimecodeTests | 014 的整工作流人工签核 |
| 029 | `tst_mediasupport.qml`、`tst_mediaprocessing.qml`：有限支持事前说明／明确确认、已有结果和源不改 | 逐种外部格式及发行环境 |
| 030 | `tst_mediasupport.qml`、`tst_sequenceformat.qml`：用户可查格式／单素材／工程规模／尺寸／帧率／色彩／时长／轨道支持状态；未知不称支持 | 工程总素材容量及接近上限的性能仍待确认 |
| 031 | `tst_mediasupport.qml`、`tst_sequenceexport.qml`：不支持项拦截、具体原因、其余可处理项保留 | 发行环境中更多输入／硬件 |
| 032 | `tst_mediasupport.qml`、`tst_sequenceexport.qml`：关键未知字段不进入已核验处理／最终输出 | 不能用显式审阅解释替代原片母版色彩确认 |

## 本轮结论

本机验收**未通过，继续验证中**。可复核的稳定基线仍是上文引用的串行构建 118/118、合并 CTest 150/150 及 offscreen QML 465/465；其后工作台方法持久化有 3/3 Windows 专项、自然片段导入／预览／导出有 3/3 实材流程和独立音画解码记录。150% 下修正后的剪辑关闭／重开／预览专项当次报告 5/5 通过，代理生成与工作进程回归当次报告 2/2 通过；二者的 `app/build/` 输出随后未能保留，不能作为当前可交付验收证据。

长素材第六轮代理压力流程没有执行。已保留的第五轮日志在代理 180 秒期限处失败；代码已将期限按素材时长扩展并提高工作进程允许上限，但较长素材路径仍须重新实测。最终 Windows QML 运行报告 **392 通过、61 失败、12 跳过**，其间媒体工作进程及 CMake 构建缓存消失，失败集中包含“本机媒体任务组件不可用”和随后的依赖场景错误，故该次运行不能判为产品回归通过。100% 原生窗口复测与 QML 同时运行，150% 原生窗口专项也与 QML 重叠；这两组结果均不用于验收。旧失败记录保留，不能被本段覆盖。

需要恢复固定依赖和完整 `app/build/` 运行目录后，串行重建并重新保存代理回归、Windows 100%／150% QML 与原生窗口、自然长片压力测试的日志和清单，再完成逐项 AC 的最终对照。自然影片绿幕指标仍显示软边误差明显；真实 SDR/HDR 显示器、耳机／扬声器、Narrator、五台独立摄影机及人工创作质量判断、干净 Windows 安装和发行许可确认仍没有通过记录。资源边界拒绝、抽样内存、静态依赖检查或无提示均不等于完整质量／性能／发行验收。
