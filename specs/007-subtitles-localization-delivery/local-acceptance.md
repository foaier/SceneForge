# RFC-007 本机实现与验证

2026-12-15，Windows 11，工作区 `D:/MyCode/SceneForge`。**本机可验收范围通过，TASK-R007-001–009 已关闭；RFC-007 整体验收仍未关闭。** 本轮修改未提交；以最终构建和测试日志对应的工作树为准。此记录证明本机功能和自动化结果，不代表七个平台审核、发行许可、自然素材、真实读屏或 RFC-008 规则/标识写入验收。

[机器可读验证回执](local-validation-receipt.json) 记录当前 Git HEAD、46 个变更源码/测试文件及验证日志的 SHA-256，并明确各项外部验收均未通过。最终完整界面日志另存固定文件名，避免后续测试覆盖通用结果文件。

## 环境与可重复命令

- Qt 6.11.2 / MinGW 13.1，CMake + Ninja。
- libzip 1.12.1、zlib 1.4、PDFium 160.0.8179.0 已恢复；正式构建目录 `app/build/rfc007-full`。
- 固定 FFmpeg 8.1 SDK 压缩包 SHA-256：`e049b54216721009e113c226bbe8f9f851fc3110d999cfe35f9dcb8099bcf15b`；MLT 7.42.0。OpenCV 4.12.0 及运动分析组件已从固定源码恢复，未通过条件不再写为“未配置”。
- OpenCV 源码提交 `49486f61fb25722cbcf586b7f4320921d46fb38e`，压缩包 SHA-256 `8f00b42869ab2836be36090f6631ae4c38ba59171e22a69a8e0f92f8ef1771d4`；contrib 提交 `d943e1d61c8bc556a13783e1546ee7c1a9e0b1cf`，SHA-256 `79b55fa0d0edc6b2766f20cc97baf9dcee5f974870d5afeb1f8e3c623623b59b`。直接连接停滞后经公开下载中继取得，均与仓库预定摘要一致；[构建回执](../../app/build/media-opencv/sceneforge-build-receipt.json)、[编译日志](../../app/build/rfc007-full/rfc007-opencv-prepare-final.txt)、[正式组件构建](../../app/build/rfc007-full/rfc007-build-with-motion.txt)。

```powershell
$env:PATH='E:/Qt/6.11.2/mingw_64/bin;E:/Qt/Tools/mingw1310_64/bin;' + $env:PATH
cmake --build app/build/rfc007-full --parallel 4
ctest --test-dir app/build/rfc007-full --output-on-failure --parallel 4

# Windows 平台专项；依次运行，避免多个界面争用焦点。
$env:QT_QPA_PLATFORM='windows'
$env:QT_SCALE_FACTOR='1' # 第二轮改为 1.5；这是 Qt 缩放，不修改 Windows 显示设置。
& app/build/rfc007-full/ProjectUiTests.exe -input app/tests/qml/tst_subtitles.qml
& app/build/rfc007-full/ProjectUiTests.exe -input app/tests/qml/tst_dialoguelines.qml
& app/build/rfc007-full/ProjectUiTests.exe -input app/tests/qml/tst_sequenceformat.qml
& app/build/rfc007-full/ProjectUiTests.exe -input app/tests/qml/tst_projectpackage.qml
& app/build/rfc007-full/ProjectUiTests.exe -input app/tests/qml/tst_sequenceexport.qml
```

## 结果

| 检查 | 结果与证据 |
|---|---|
| 正式全部目标构建 | 成功，包含已恢复的运动分析组件；[最终构建](../../app/build/rfc007-full/rfc007-build-with-motion.txt)，先前[完整构建](../../app/build/rfc007-full/rfc007-build-final.txt)和[增量构建](../../app/build/rfc007-full/rfc007-build-final-incremental.txt)保留 |
| 核心 CTest | 150/150 通过、0 失败，1101.04 秒；[日志](../../app/build/rfc007-full/rfc007-ctest-core.txt) |
| 最终受影响 C++ 回归 | 15/15 通过、0 失败，75.78 秒；含资料包创建/预览/恢复/存储、对白/录音、字幕轨/交换、预设和导出计划；[日志](../../app/build/rfc007-full/rfc007-final-affected.txt) |
| 最终集成 CTest | 3/3 通过、0 失败，692.27 秒；FrameMotionAnalysisTests / SequenceMotionTests / ProjectUiTests 分别为 1.34 / 34.33 / 656.59 秒；[日志](../../app/build/rfc007-full/rfc007-final-integration.txt) |
| 最终完整界面回归 | 473 项通过、0 失败、0 跳过、0 黑名单，QtTest 耗时 654.694 秒；[固定日志](../../app/build/rfc007-full/rfc007-project-ui-final.txt) |
| 交付范围端到端 | 3/3，0 失败/跳过；实际静音独立解码、字幕旁车时间、处理理由、原版保持；[日志](../../app/build/rfc007-full/rfc007-final-scope-ui.txt) |
| Windows Qt 100% / 150% | 每轮 44 项通过、0 失败/跳过：字幕 11、对白 6、规格 6、资料包 8、导出 13；日志 `app/build/rfc007-full/rfc007-windows-{100,150}-tst_*.txt`，截图位于对应 `screenshots` 目录 |
| 全量界面首轮（历史失败） | 468 通过、5 失败、0 跳过，691.275 秒；[原始日志](../../app/build/rfc007-full/rfc007-project-ui-full.txt)。两项测试夹具已修复，三项缺少运动分析组件的条件已消除；最终 473 项全量回归通过。首轮本身仍记为失败 |

核心全量在最后一批预设/范围/批量导入增强测试补齐前启动；最终 15 项回归覆盖这些变化。QtTest 数量包括各组初始化/清理函数，不等同独立需求数量。所有样本为自动化夹具，不计为自然素材人工验收。

## 验收追踪

| AC-DEL | 已实现与自动化依据 | 完整验收边界 |
|---|---|---|
| 001、011 | SubtitleTrack/SubtitleTrackExchange/SubtitleCueExchange、字幕 QML；关联录音草案、编辑、拆分/合并、纯文本 SRT/VTT 往返 | 草案使用已有对白文字和已确认录音时间，未承诺未知语音自动转写；自然对应关系另审 |
| 002、021、022 | DialogueLine/DialogueAudio、存储、对白与字幕 QML；原文隔离、候选互斥、旧来源失效、词条复用、超长定位/时长 | 多集译名与语气、自然阅读人工审核 |
| 003 | SequenceFormat、画幅副本 QML、既有片段画面效果/版本比较测试 | 人物裁切与构图美感另审 |
| 004、007、012、013、019、023、027 | SequenceFormatInspector、SequenceFormat；七平台模板与自定义参数、字段来源/状态、停用/恢复、旧预设显式合并、项目包携带 | 没有取得官方参数正文，保持待核实；不报告平台要求已满足 |
| 005、009、016–018、028 | SequenceExportPlan、导出 QML；MP4、WAV、ProRes/DNxHR 实际编码、全文件独立解码、字幕旁车与静音范围、重新导入 | 专业母版为 Rec.709 SDR；发行许可另行核验 |
| 006 | 交付检查定位、字幕样式与画面预览，Tab 焦点路径及名称 | 当前提供人工遮挡复核线索，没有自动确认自然人脸是否被遮挡 |
| 008 | 导出 QML 的取消/重试/不覆盖；项目保存恢复、数据库失败/事务回归 | 未以破坏用户磁盘的方式制造真实磁盘耗尽 |
| 010、025、026 | FrameRateMapping、SequenceFormat/Inspector、SequenceExportPlan；有理数帧率、转换提示、明确尺寸、上采样限制 | 自然运动流畅度及外部播放器观看效果另审 |
| 014、020 | ShotMediaAsset 批量继续；MediaCompatibility/MediaProbe/解码工作进程、专业母版重导入 | 登记成功与实际解码成功分开；部署机器需具备相同能力 |
| 015、024 | ProjectStorage、ProjectPackage 系列及资料包 QML；中英内容/混合绑定筛选、未选声音/字幕/注释排除、跨位置恢复再编辑 | 视频内嵌音轨随视频保留；细分范围清混合历史，完整包保留历史/预设 |
| 029、032、033 | SequenceFormat 的交付历史回归；必需标识阻断、无法判定不可忽略、处理理由、旧记录拒绝、目标/修订变更失效、重开持久化 | RFC-008 后续已接入规则依据/不确定性、可见提示及 MP4/MOV 文件内标识实际写入与回读，见 [RFC-008 验证](../008-rights-privacy-compliance/acceptance.md)。真实场景适用、国标字段和外部验收仍开放 |

## 本轮发现并修复

- 细分资料包排除声音时，移除 `speechPlan`，而非留下解码器不接受的空对象；保留的字幕同时清除对白和录音身份，成为独立段。
- 语言筛选清掉同一英文剪辑中混入的中文对白音频与中文字幕绑定；预览和输出使用同一数据库过滤逻辑。
- 默认完整包不启用语言/版本限制，保留完整历史和项目预设；预览 token 包含交付检查/预设历史修订。
- 旧版本机预设有显式迁移入口，保留项目已有设置且重复导入幂等。
- 字幕合并文本框曾吞掉 Tab，导致预览不可达；现所有多行输入有 Tab/Shift-Tab 导航，新增控件进入焦点链并自动滚入可见区域。
- 深色主题的新预设输入占位文字已显式设置可读颜色。
- 全量界面检查发现本地化测试持有会随排序改变的 QVariant 列表引用，新增同名词条后误改原条目；测试改为保存固定 ID。旧设定类型数量断言从 9 更新为包含本地化词条的 10，保留类型名称断言。两项均已定向复测，旧失败日志保留。

人工结果填写于 [人工验收表](manual-acceptance.md)。未出现真实执行人、素材、操作与证据前，不把自动化或截图记为人工通过。
