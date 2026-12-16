# SceneForge 产品规范

本目录按产品 topic 组织 RFC。每个 topic 的 `spec.md` 是该领域当前版本的 RFC，RFC 编号保留在文档元数据与标题中；文档元数据中的状态决定它是讨论稿还是已确认基线。topic 专属的实施任务与该规范放在同一目录。

## 目录规则

- `specs/<topic>/spec.md`：该 topic 当前版本的规范；确认基线后，以此作为需求来源。
- `specs/<topic>/tasks.md`：与该 topic 对应的开发任务拆分；没有专属任务时不创建。
- RFC 之间使用相对链接，并以 RFC 编号作为跨文档引用依据。
- 全局技术架构、开发规范和阶段路线放在 `docs/development/`；视觉设计放在 `docs/design/`。
- 暂不为常规文档优化或实施细化创建变更档案。发生已确认需求变更时，再按实际需要增加变更提案与归档流程。

## Topic 索引

| Topic | RFC 文档 | 任务 | 范围 |
|---|---|---|---|
| `001-product-overview` | [RFC-001 产品总纲](001-product-overview/spec.md) | — | 产品目标、全局范围、通用需求与 RFC 索引 |
| `002-story-and-script` | [RFC-002 作品、故事与剧本](002-story-and-script/spec.md) | [开发任务](002-story-and-script/tasks.md) | 作品结构、创作简报、创作圣经、故事和剧本 |
| `003-storyboard-and-visual` | [RFC-003 场次、分镜与视觉资产](003-storyboard-and-visual/spec.md) | [开发任务](003-storyboard-and-visual/tasks.md) | 场次、镜头、视觉参考与连续性 |
| `004-ai-video-animation` | [RFC-004 AI 视频与动画](004-ai-video-animation/spec.md) | [开发任务](004-ai-video-animation/tasks.md) | 视频、动画及镜头生成 |
| `005-voice-sound` | [RFC-005 对白、配音与声音](005-voice-sound/spec.md) | [开发任务](005-voice-sound/tasks.md) | 角色声音、配音、音乐、音效与口型同步 |
| `006-editing-effects` | [RFC-006 剪辑、特效与媒体处理](006-editing-effects/spec.md) | [开发任务](006-editing-effects/tasks.md) · [32 项 AC 本机证据索引](006-editing-effects/local-acceptance.md) | 时间线、专业剪辑、效果与媒体工具 |
| `007-subtitles-localization-delivery` | [RFC-007 字幕、语言版本与交付](007-subtitles-localization-delivery/spec.md) | [开发任务](007-subtitles-localization-delivery/tasks.md) · [本机验证](007-subtitles-localization-delivery/local-acceptance.md) · [人工验收](007-subtitles-localization-delivery/manual-acceptance.md) · [外部条件](007-subtitles-localization-delivery/external-acceptance.md) | 字幕、本地化、多画幅和成片交付 |
| `008-rights-privacy-compliance` | [RFC-008 来源、授权、隐私与内容标识](008-rights-privacy-compliance/spec.md) | [任务](008-rights-privacy-compliance/tasks.md) · [使用](008-rights-privacy-compliance/usage.md) · [验收](008-rights-privacy-compliance/acceptance.md) · [人工核对](008-rights-privacy-compliance/manual-acceptance.md) | 素材权利、隐私、AI 来源和发布标识 |

RFC-001 是产品总纲；RFC-002 至 RFC-008 是专题规范。专题规范细化对应领域，不应与总纲产生静默冲突。若需求归属不清或跨多个 topic，应在 RFC-001 和相关专题规范中明确交叉引用。

## 实施状态（2026-12-09）

以下区分功能实现和完整验收；需求文档的 `discussion-draft` 等状态不代表开发完成度。详细证据以各专题的最新任务记录为准，历史测试数量不作当前全产品通过结论。

| RFC | 当前状态 | 尚未关闭的范围 |
|---|---|---|
| RFC-001 | 产品总纲，随专题交付核对 | 不作为一个独立功能模块计入完成数量 |
| RFC-002 | 本机实现与对应自动化已完成，完整验收未关闭 | Word／Final Draft 实际互操作、完整读屏、隔离环境存储故障及跨 RFC 集成验收；见[收尾检查](002-story-and-script/closure.md) |
| RFC-003 | 本机实现与对应自动化已完成，待外部验收 | 真实图片服务协议、条款与输出权利核验，Windows 100%／150% 与 Narrator 人工记录；见[外部验收](003-storyboard-and-visual/external-acceptance.md) |
| RFC-004 | 部分实现，受服务选型条件影响 | 真实视频／动画适配器、自动视觉差异分析及真实服务和人工验收；不是只剩测试，见[任务当前结论](004-ai-video-animation/tasks.md#11-当前结论) |
| RFC-005 | 当前本机范围已完成，完整需求未关闭 | 完整表演语音、音乐／音效生成、声音克隆、口型同步仍需服务选型、适配及真实验证；听感、物理时延和 Narrator 待人工验收，见[外部条件](005-voice-sound/external-acceptance.md) |
| RFC-006 | 正在实施，14 项任务中 9 项已关闭、5 项开放；001–009 已关闭 | 006 的代理能力已覆盖 4096×2160 到 1920×1012 的像素对应及 128 轨／10000 片段结构边界；作品总素材容量仍明确待确认，长片性能归入 014。009 已完成调色、HDR 显示转换说明、波形图／直方图同步及 PQ→SDR 输出的 Rec.709 标记和实帧 PNG 检查，真实设备观看归入 014。010 的遮罩、色键、滤镜、运动分析、稳定／跟踪、动态图形和字幕样式已完成本机接入与对应验证，自然素材质量未关闭。011 的片段／整轨自动化、均衡、压缩、频率选择性降噪、混响、前瞻限制器及跨轨对白电平侧链已有实际 PCM、格式 28→29 兼容读取、撤销／重做与处理／旁路对照；序列分析已实现单／双声道 BS.1770-4／EBU R128 标准 LUFS 综合测量并经 FFmpeg 参考校准，同时提供 4×真峰值估计和已确认同步基准的结构偏移。授权自然对白的掩蔽／失真复核和设备听感仍开放。012 的单轨 MP4/AAC、时间线 PCM WAV、PNG 抽帧、声音 WAV 提取、独立转换／批量／尺寸方向裁切／拼接／合声／换轨均有本机实现与专项证据；视频帧及声音抽取结果可经来源旁车导入剪辑并回指到成片来源清单，图形轨图片也进入导出来源清单；外部授权素材、发行编解码／许可及 014 联合验收仍待完成。013 已有按剪辑版本／修订持久化的多区间问题工作台、跨区间提示合并和复核状态；近黑／抖动／字幕遮挡／比例／运动模糊及同步基准偏移都只是需人工复核的线索，运动模糊自然素材误报率、真实口型／声学同步、对白判断及字幕可读性仍未通过。014 完整集成／性能／人工验收仍开放。当前代理不支持精确 59.94，原件仍按实际帧率处理，见[任务台账](006-editing-effects/tasks.md)、[外部条件](006-editing-effects/external-acceptance.md)和[人工验收步骤](006-editing-effects/manual-acceptance.md) |
| RFC-007 | 本机可验收范围通过，001–009 已关闭；整体未验收 | 字幕交换/交付、译文候选/目的/时长、独立画幅副本、ProRes/DNxHR 母版、项目预设、范围包和交付检查历史已接入。核心基线 150/150、最终受影响回归 15/15、完整界面 473 项通过；真实官方规则、自然素材/读屏、发行许可及 RFC-008 的真实发布适用条件仍由 010 追踪；RFC-008 本机标识写入与回读已验证。见[本机证据](007-subtitles-localization-delivery/local-acceptance.md)及[任务台账](007-subtitles-localization-delivery/tasks.md) |
| RFC-008 | 软件需求与工程验收完成，001–012 关闭 | 57 条 REQ/41 条 AC 对账；界面 488/488、独立包 36/36，核心全量 156/157 后超时项单独 1/1 通过。补齐主程序 QML 迁移与探测进程运行库，完整便携包 2434 文件摘要及 14 EXE/183 DLL 检查通过。真人听读、具体服务条款和公开发行条件另行记录，见[验收](008-rights-privacy-compliance/acceptance.md)及[完成口径](008-rights-privacy-compliance/completion-scope.md) |

RFC-006 的 013 在 2026-12-09 增加了按版本／修订保存的多区间检查批次、跨区间提示汇总、区间替换和确认理由／忽略／关闭／重新打开状态；另可报告确认同步组相对保存基准的结构偏移并回跳实际轨道／片段，不检测口型或声学同步。完整分析覆盖、运动模糊与自然素材人工核验仍开放。011 的带起音／释放前瞻限制器、频率选择性降噪、跨轨对白电平侧链、BS.1770-4／EBU R128 单／双声道测量及格式 28→29 兼容读取有实际 PCM 证据；自然对白的掩蔽／失真判断和设备听感尚未关闭。RFC-006 的逐项本机自动化范围见 [32 项 AC 本机证据索引](006-editing-effects/local-acceptance.md)；其余未决范围及外部条件以 [任务台账](006-editing-effects/tasks.md) 和 [外部条件记录](006-editing-effects/external-acceptance.md) 为准。

新增同步偏移、媒体提取来源回指、图形轨图片清单与 BS.1770-4 响度后，已重建全部测试目标并在当前快照完整运行 CTest **149/149、0 失败**；`ProjectUiTests` 为 **465/465 QML、0 失败／跳过**。最终日志 `app/build/rfc006-final-all-build-20261209.txt`、`app/build/rfc006-final-full-ctest-20261209.txt`、`app/build/project-ui-results.txt`。外部自然素材、真实设备、长片性能、Windows／Narrator、干净机部署和发行许可仍未验收，RFC-006 仍保持 9 项关闭、5 项开放。

用户已暂缓的外部服务选型和人工验收继续保留，不重复要求提供密钥或安装软件；这些条件不阻塞 RFC-006 可独立完成的本机任务。

RFC-006 运动效果阶段的 4 个不同 CTest 目标通过，覆盖模型、存储、既有素材参照，以及真实视频分析→采用→保存→稳定／跟踪画面的联合链路；150% 运动界面专项 5/5 通过。该阶段主程序重建和完整 QML 429/429 通过，后续动态图形阶段为 434/434，字幕样式阶段为 439/439。这些是各阶段历史证据；自然素材质量、真实设备和人工验收尚未关闭。

中断后的声音自动化接入已补齐，39 个不同 CTest 目标分批通过，包含实际逐采样混音、44.1 kHz 原生裁剪的分数相位、保存失败回滚、撤销重做、资料包及当时的 schema v1→v63 迁移；这是受影响目标回归，未运行全量 CTest。声音阶段完整 QML 为 445/445，最终 150% 声音窗口专项 6/6 通过。随后新增导出路径的 AAC 采样长度修复、真实编码／解码、PQ→SDR 字段及代理原件回指检查，导出专项 6/6 和完整 QML 451/451 通过，0 失败／跳过。测试数量包含初始化和清理。此后声音处理器接入新增实际 PCM／事务测试和处理器界面专项；进一步的声音侧链、频率选择性降噪、单／双声道 BS.1770-4／EBU R128 测量和选段回跳均以本机测试验证，授权自然对白及实际设备听感仍待人工验收。完整媒体处理与成片检查继续按 [RFC-006 任务台账](006-editing-effects/tasks.md) 推进。

完整时间线 PCM WAV 混音输出加入后，导出专项 **8/8**、共享序列计划／预览／渲染回归 **3/3**以及完整 QML **456/456、0 失败／跳过**通过；详见 RFC-006 任务台账。WAV 输出只是 TASK-R006-012 的一部分，不能据此把五项开放任务或 RFC-006 整体标为已验收。
