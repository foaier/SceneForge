# RFC-007 外部资料与人工条件

## 官方平台资料

RFC-007 要求预设明确覆盖抖音、快手、微信视频号、哔哩哔哩、TikTok、YouTube Shorts、Instagram Reels。不得凭经验填写“平台要求”。每个字段只有在存在可访问的当前官方来源、明确适用地区/场景和内容类型、核实日期及复核期限时才可标为“已核实的平台要求”。产品估值只能标“产品建议”；来源缺失、来源非官方或过期时为“待核实/已过期/未知”。预设不保证审核、推荐或播放结果。

| 平台 | 官方资料链接 | 适用地区/内容类型 | 最近核实 | 下次复核 | 当前状态 |
|---|---|---|---|---|---|
| 抖音 | [开发 API 入口](https://developer.open-douyin.com/docs/resource/zh-CN/dop/develop/openapi/video-management/upload-video) | API 场景；不能推及普通发布 | — | — | 200，仅导航；参数未核实 |
| 快手 | [开放平台](https://open.kuaishou.com/platform/openApi?menu=13) | 待核实 | — | — | 200，JavaScript 外壳；未核实 |
| 微信视频号 | [视频号助手](https://channels.weixin.qq.com/platform) | 待核实 | — | — | 200，登录/JavaScript 外壳；未核实 |
| 哔哩哔哩 | [创作中心](https://member.bilibili.com/platform/home) | 待核实 | — | — | 200，无规则正文；未核实 |
| TikTok | [帮助中心](https://support.tiktok.com/en/using-tiktok/creating-videos/camera-tools) | 待核实 | — | — | 连接关闭；未核实 |
| YouTube Shorts | [官方帮助](https://support.google.com/youtube/answer/15424877?hl=en) | 待核实 | — | — | 请求超时；未核实 |
| Instagram Reels | [官方帮助](https://www.facebook.com/help/instagram/1038071743007909) | 待核实 | — | — | 连接关闭；未核实 |

应用当前只提供明确标为“建议模板”的通用起点，并将缺少官方来源的字段标为“待核实”；本表没有官方规则核验记录。字段上的 RFC-007 通用建议不表示平台规定。

以上入口访问于 2026-12-15；访问日期不填作规则核实日期。取得可读官方正文后，须按发布入口、地区、内容类型逐字段登记原文依据、核实日期与复核期限，再重新运行交付检查。

## 其他外部验收

- ProRes/DNxHR 编码输出须按随附编解码器和发行许可确认可用性；UI 中不得把未安装/不可许可的编码器显示为可输出。源媒体解码支持由 RFC-006 负责，本 RFC 不伪造色彩元数据。
- 需在 Windows 100%/150% 缩放完成字幕、平台预设和导出流程键盘/Narrator 人工检查。自动 QML 测试不能替代读屏、实际显示安全区、人物遮挡和字幕自然阅读速度判断。
- 需用用户有权处理的多语言及自然画面素材复核译文语气、遮挡线索、构图和音画阅读效果。机器的阅读速度、区域边界或遮挡分析只能作为待复核线索。
- RFC-008 对真实来源、授权和文件级 AI 标识的判断是跨领域依赖。无法获知个人/服务关系事实时须显示“无法判定”，而不是要求用户选择法律身份。

## 2026-12-15 本机能力与官方访问证据

- 正式构建 `app/build/rfc007-full` 已恢复固定 libzip 1.12.1、zlib 1.4、PDFium 160.0.8179.0、固定 FFmpeg 8.1 SDK 和 MLT 7.42.0。先前 `app/build/rfc007` 缺少依赖的记录已被本次成功构建取代。
- 实际 ProRes 422 HQ、DNxHR HQX/MOV 输出已完成独立全文件解码及重新导入；检查包含编码 profile、10-bit 4:2:2、Rec.709 SDR、帧数、48 kHz/24-bit PCM 采样数。自动化通过不等于发行许可批准或自然素材质量通过。当前导出仍限单文件 8 GiB、音频暂存 2 GiB；没有把上采样描述为恢复源细节。
- 2026-12-15 11:47（Asia/Shanghai）尝试访问七个平台官方入口，原始 URL、HTTP 状态/错误、访问时间和已收到页面 SHA-256 记录于 [访问回执](official-source-receipts.json)。抖音返回导航但无参数正文；快手、视频号和哔哩哔哩返回 JavaScript 页面外壳；TikTok/Instagram 连接被远端关闭；YouTube 请求超时。HTTP 200 不能替代规则核实。因此七个平台字段继续标为建议/待核实，无字段被标为已核实的平台要求。
- 本机已接入交付检查的目标与来源快照、问题定位、一般项处理理由、旧依据保存和变更后待复核状态。RFC-008 后续已接入官方依据和适用不确定性、用户交付约定、画面可见提示及 MP4/MOV 自定义文件内来源字段的实际写入与独立回读；普通忽略不能移除必需项。尚未取得的真实法律/平台适用条件仍为“无法判定”，自定义字段不等于国标认证。见 [RFC-008 验证](../008-rights-privacy-compliance/acceptance.md)。
- OpenCV 4.12.0 与运动分析工作进程已从仓库固定源码恢复，记录见 [本机验证](local-acceptance.md)。恢复既有运动分析不代表已经实现自动人脸遮挡确认；自然人物遮挡、主体裁切、语气/阅读速度和 Narrator 仍需要真实人工证据。

## 2026-12-17 官方正文复查

重新访问 YouTube Shorts 帮助与 YouTube 编码建议、TikTok 拍摄帮助和 Instagram Reels 帮助。四次请求分别超时或连接被关闭，仍未取得可核实的官方规则正文；详见[本次回执](official-source-recheck-20261217.json)。另用 PowerShell 重试 YouTube/TikTok 也未取得正文。未据此填写平台参数、核实日期或复核期限，原有字段继续为建议／待核实，TASK-R007-010 保持开放。本次未重新访问其余四个平台，不把 2026-12-15 的访问记录改写成本次结果。
