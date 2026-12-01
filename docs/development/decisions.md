---
title: 技术决策记录
doc_id: DEV-007
version: 0.14-draft
date_created: 2026-11-27
last_updated: 2026-11-30
status: discussion-draft
---

# 技术决策记录

## 已确认的产品/技术边界

| 编号 | 决定 | 来源 |
|---|---|---|
| ADR-001 | 桌面界面使用 Qt 6、C++20、QML/Qt Quick | 用户确认 |
| ADR-002 | 用户可在设置中指定作品资料库位置 | 用户确认“自定义设置目录” |
| ADR-003 | 文本、图片等能力分别配置 AI 服务；单任务可以临时换服务 | 用户确认 |
| ADR-004 | 首阶段侧重剧本、分镜、参考图和基础媒体探测；视频生成后置 | 用户此前确认的首发产物和本轮开发范围 |
| ADR-005 | RFC-001 至 RFC-008 的长期产品范围保留；首阶段排序不取代 RFC 优先级 | 产品基线解释 |
| ADR-006 | C++ 代码遵循标准 C++20；代码注释使用中文；每个源文件保持单一、内聚的职责 | 用户确认的开发规范 |
| ADR-007 | 源文件使用 UTF-8；命名风格保持一致；错误不得静默忽略、日志不得记录敏感内容；按领域和外部边界编写测试；第三方依赖固定版本并审查许可证 | 用户确认的开发规范 |
| ADR-008 | 产品中文名为“镜造”，英文名为“SceneForge”；中文用户界面和中文文档以“镜造”为主称呼，仓库名及英文标识保留“SceneForge” | 用户确认的产品命名 |
| ADR-009 | 首阶段资料库仅支持本机固定 NTFS 路径和单个应用进程写入；网络共享、同步盘、可移动磁盘、跨卷移动及多进程并写不支持 | TASK-R002-000 存储原型验证 |

## 暂定技术方案

| 编号 | 暂定方案 | 验证方式 |
|---|---|---|
| ADR-T-001 | 模块化单体，领域逻辑与 QML、存储和外部服务分层 | 用项目/剧本/分镜的垂直切片验证依赖方向与测试能力 |
| ADR-T-002 | 首阶段采用每个作品独立目录、SQLite 元数据和作品目录内媒体文件；经原型验证的支持边界为本机 NTFS、单个应用进程写入 | TASK-R002-000 原型验证；其他路径及多进程场景明确列为不支持 |
| ADR-T-003 | 首阶段通过 QProcess 调用 ffprobe/FFmpeg，不静态链接媒体库 | 验证 Windows 打包、取消、非 ASCII 路径、退出码及许可证清单 |
| ADR-T-004 | 文本/图片使用能力适配器；默认服务按能力配置，单任务可覆盖 | 模拟服务契约测试、密钥存储和用户确认流程 |
| ADR-T-005 | 时间线交换可评估 OpenTimelineIO；完整媒体引擎选择不在阶段 1 冻结 | 阶段 0/4 前用真实素材做引擎对比原型 |

## RFC-002 收尾的 FDX 有限接入决定（2026-11-30）

新增公开仓库 `wildwinter/screenplay-tools` 的 `tests/TestFDX-FD.fdx` 样例验证（此前已下载；MIT 许可随样例保留）。这是社区提供的 Final Draft 导出样例，不能据此证明其全部编辑器版本。样例根版本为 5；自有读取器原先只接受 1/2/3，现增加经过该样例验证的 5。独立 XML 核对 16 段正文与类型一致，49 个扩展/设置项默认排除并显示转换说明；场号、标题页、SceneProperties 均有说明。自有输出经过独立 Python `screenplay-tools` 解析和输出，再由原生读取器读回，16 段一致。

这些证据满足基础六类段落与已列明扩展损失的有限接入依据，允许 FDX 进入与 Fountain 相同的人工校正、原件保留和导出预览流程。此决定更新下方旧的“产品接入门槛未解除”记录，不把社区文件或独立解析器往返表述为真实编辑器 GUI 往返。完整编辑器、分页/字体、辅助技术以及未知扩展的兼容性验收仍开放。无需安装或使用 Fade In。证据及复现见 [FDX 原型](../../app/prototypes/fdx-exchange-probe/README.md)。

## 待决策/需验证事项

- **DEC-001 最低 Windows 版本**：RFC-001 指定 Windows 10/11 优先。Windows 10 Home/Pro 常规支持已于 2025-10-14 结束；产品可兼容 Windows 10，但是否将其列为持续支持平台、以及具体版本，需要确认更新策略后确定。
- **DEC-002 Qt 与 FFmpeg 发行许可**：按实际 Qt 模块、FFmpeg build flags、编解码器和分发方式审查；调用子进程不免除随应用分发二进制的责任。
- **DEC-003 剧本文档库**：PDFium 原生 C 接口已通过 C++20 构建和代表性输入验证，作为 PDF 文本提取优先候选；DOCX 原生容器/结构原型也已通过，可启动有限 DOCX/PDF 读取校正子范围。其他格式互操作、正式集成和辅助技术验证未关闭，完整决策保持开放。结论见下文 TASK-R002-016 记录。
- **DEC-004 专业剪辑引擎**：阶段 4 前比较 MLT 和其他成熟方案；FFmpeg CLI 不承担实时时间线编辑器职责。
- **DEC-006 安装与更新**：MSIX、MSI 或其他 Windows 安装方式，自动更新与离线安装策略待发行模式确定后决策。
- **DEC-007 Windows 发行架构**：首发 x64 是否唯一支持，ARM64 是否列入兼容计划。
- **DEC-008 基础媒体预览后端**：阶段 0 比较 Qt Multimedia 与其他已验证解码/播放方案在代表性素材、硬件加速、失败降级和许可证上的表现；FFmpeg/ffprobe 的探测和抽帧能力不能直接作为播放能力结论。

所有待决策项在影响的开发阶段开始前关闭；若决定改变已确认产品需求，先更新相应 RFC。

## TASK-R002-000 存储原型验证结论

- **结论**：首阶段可按 ADR-T-002 实现每个作品独立目录、SQLite 元数据及同目录媒体资产；只承诺本机 NTFS 路径和单个应用进程写入。写入锁、事务迁移、WAL 下的一致快照、恢复到新目录及同卷移动后重开均有原型结果。
- **失败语义**：只读 ACL、SQLite 只读连接、缺失父目录和模拟容量耗尽均产生可见失败；容量失败没有改变已提交数据。产品编辑器仍须保留未保存内容并显示未保存/保存失败，不得把原型错误处理等同于用户界面验收。
- **备份依据**：SQLite `VACUUM INTO` 在含已提交 WAL 内容的活动连接上创建快照；快照通过 `PRAGMA integrity_check`，复制到新目录后可重新打开。首阶段备份实现采用 `VACUUM INTO` 或 SQLite Online Backup API；禁止在 WAL 写入期间只复制主数据库文件。
- **明确不支持**：网络共享、同步盘、可移动磁盘、跨卷移动和同一作品的多进程写入未验证，不列入首阶段支持范围。多连接锁争用原型仅验证同一进程内的 SQLite 连接。
- **验证限制**：容量不足通过 `PRAGMA max_page_count` 模拟数据库满并验证 SQLite 错误与已提交数据保留；没有实际耗尽 NTFS 卷。真实卷空间不足、系统级崩溃和断电恢复仍须在阶段 1 存储集成测试中覆盖。
- **证据**：[`app/prototypes/storage-probe`](../../app/prototypes/storage-probe/README.md)，开发机运行结果：Qt 6.11.2、SQLite 3.53.4、MinGW 15.2.0、NTFS；主原型与拒绝写入 ACL 检查通过。

## TASK-R002-016 剧本文档格式与依赖调查

**检查日期：2026-11-28；补充验证：2026-11-29、2026-11-30。状态：部分完成。** 本机 LibreOffice 26.8.3.1 已完成 DOCX 打开/往返和 PDF 导出；Microsoft Word、Final Draft/Fade In 和屏幕阅读器仍未验证。2026-11-30，PDFium 160.0.8179.0 的原生 C 接口通过现用 MinGW 13.1.0/C++20/Qt 6.11.2 构建和独立原型 CTest，成为 PDF 文本提取优先候选；不需要等待 Qt PDF 模块安装。PdfPig 保留作历史对照工具。同日，libzip 1.12.1/zlib 1.4 已按现用工具链重建，DOCX 容器与 Qt XML 结构读取通过正常/异常样例及真实 Writer 文件验证。DOCX 与 PDFium 联合原型 CTest 4/4 通过，可启动对应的有限导入校正子范围；同日后续已完成有限产品导入及草稿恢复，见本节补充记录；其他格式及整体互操作验收仍保持开放。

| 格式/用途 | 首阶段拟定范围 | 样例结果与证据 | 当前结论 |
|---|---|---|---|
| Fountain 导入/导出 | 有限基础语法、原文保留与逐段校正；隐藏内容默认排除，未知结构和输出降级明确提示 | 自有 Qt Core 解析/输出原型 1/1，通过 11 段语义正文往返及独立 fountain-js 1.2.4 显示文本对照；异常 UTF-8、注释、限额和文件保护有测试 | 基础子范围已接入；完整方言、真实编辑器 GUI、自动分集与辅助技术未验收，详见[Fountain 验证](../../app/prototypes/fountain-exchange-probe/README.md) |
| FDX 导入/导出 | 有限支持常用剧本段落和已验证的场景编号；已知支持的扩展信息逐项核对，未识别 XML/属性必须保留原件并列入损失预览 | 合成样例包含 `SceneProperties`、`SceneArcBeats`、`Summary`、`DualDialogue`、页眉动态标签及水印。候选解析器 smoke test 仅产出 9 个基础元素：未读取标题页和场景元数据，双人对白子段落变为空角色；代码将未知类型降为 Action，异常时捕获后静默返回 | 候选不可直接采用；必须有真实应用导出样例验证版本和扩展字段。没有公开官方完整 schema 的结论仅限本次检索 |
| DOCX 导入/导出 | 导入有限保留正文顺序、段落直接样式、表格归属及修订，未知构造进入校正；输出三模板及语义段落样式 | 固定 libzip/zlib 与 Qt XML 读取已有原创/Writer 样例；原生输出各 209 段经 Writer 往返正文一致，字段/语言选择由产品测试核对 | 有限导入和输出已接入；Word、完整样式继承/OOXML schema 和屏幕阅读器未验收。详见[读取验证](../../app/prototypes/document-format-probe/docx-validation.md)及[输出验证](../../app/prototypes/document-output-probe/README.md) |
| PDF 文本导入 | 仅考虑具有可提取文本层的 PDF；按页提取并进入人工校正，阅读顺序/结构无法确定时标为待确认 | PDFium 原生原型读取合成文本 213 字符、LibreOffice 两页 334/179 字符；保留中英内容、页序和补充平面字符；混合页保留无文本页，乱码提示替代字符；加密、截断及限额失败不返回部分成功。pypdf/PdfPig 的不同计数作为对照，不代表语义优劣 | 原生 C++ 构建和样例门槛已通过，优先采用固定 PDFium C 接口候选；完整许可清单、下载哈希及验证边界见[原型记录](../../app/prototypes/document-format-probe/pdfium-validation.md)。仍需产品任务隔离/取消、原件保留、结构校正及集成验收 |
| PDF 输出/扫描件 | 可打印视觉 PDF 与可访问 PDF 是不同范围；扫描图片 PDF 首阶段只保留原件、提示人工整理，不承诺 OCR。没有通过适用验证和辅助技术评估前，不宣称符合 PDF/UA 或等效可访问性要求 | LibreOffice 默认 PDF 导出包含结构树，但样例在 PDF/UA-1 自动检查下有 3 项失败。启用 PDFUACompliance 后，对带超链接 tooltip 的 DOCX 导出由 veraPDF 1.30.4 检查通过（106 条规则、1904 项检查、0 失败）；无 tooltip 样例仍有 2 项链接描述失败。未用屏幕阅读器测试 | 视觉输出可作为候选；单一合成样例已证明带标识且带可访问链接说明时可通过 PDF/UA-1 自动检查，但尚无产品导出或屏幕阅读器验收。扫描 PDF 不支持 OCR |

### 候选依赖

- **Fountain/FDX：`screenplay-tools`**。公开仓库为 MIT 许可证，C++ 代码可用 MinGW 15.2.0 编译；本次检查提交 `d0bd5587d5bbe395b12ccda2bb277ce93cf4e0a6`（2026-11-18）。候选工程测试因其引用的 `tests` 样例文件缺失而 24 个用例全部无法打开输入；自建 smoke test 发现 FDX 扩展丢失及异常静默问题。暂不作为可直接接入的依赖，Fountain 部分可作为后续对照对象。若未来采用，需保留 MIT 版权与许可文本并固定提交。
- **DOCX ZIP 容器：libzip + zlib**。libzip `v1.12.1` 为 BSD 3-Clause，zlib `v1.4` 使用 zlib license；两者可分别静态构建，组合后能读取合成 DOCX 的 8 个 ZIP 成员并取出 XML。MinGW 15.2.0 下 libzip 首次构建遇到缺少 `DWORD_MAX` 定义，增加构建期兼容定义 `DWORD_MAX=4294967295UL` 后通过；该适配需在正式依赖构建规则中复验。若静态链接，发行包仍须保留两项适用版权/许可声明。2026-11-30 已在 MinGW 13.1.0 重新构建并复验该兼容定义；重复条目、路径歧义、损坏 CRC、大小/膨胀比、XML DTD/深度及真实 LibreOffice 往返文件均有 C++ 测试。Qt Core 的 XML 读取器已用于 OPC 主部件寻址与段落、表格、修订和未知构造检查，不计算样式继承或自动接受修订。读取子范围原型已通过，详见[DOCX 验证记录](../../app/prototypes/document-format-probe/docx-validation.md)；Word 独立样本和完整发行包验收仍待完成；有限导入已集成，见本节后续记录。
- **PDF 文本提取：优先采用 PDFium 原生 C 接口候选**。固定社区构建 `bblanchon/pdfium-binaries chromium/8179`（160.0.8179.0，无 V8/XFA，Windows x64）已核对发布资产 SHA-256，现用 MinGW 13.1.0 能链接其导入库并运行 DLL。原型选用按页 Unicode 提取，以显式映射缺失提示和代理对合并保留文本。根 MIT 许可只覆盖打包工程；发行时需保留根 LICENSE 以及整个 `licenses/` 下 18 个文件中的适用版权/声明，包括 PDFium 的 BSD 风格/Apache-2.0 文本与所含组件许可。版本、哈希、来源与复现步骤见[PDFium 验证记录](../../app/prototypes/document-format-probe/pdfium-validation.md)。已加入产品读取进程构建，具备取消/超时与人工校正；完整兼容性和实际安装包仍须验收。Qt PDF 作为备选，其模块安装及授权结论不再是这条原生路线的前置条件。

本次原型目录为 [`app/prototypes/document-format-probe`](../../app/prototypes/document-format-probe/README.md)。样例和检查脚本不是产品依赖；PDFium 已覆盖代表性损坏/加密输入、Unicode 与混合页，不覆盖任意 PDF 的字体编码和阅读顺序，也不证明 OCR、屏幕阅读器或全部 Fountain/FDX 方言可用。

### 2026-11-29 补充验证记录

- LibreOffice 26.8.3.1 官方 Windows x64 MSI 的 SHA-256 与官方安装信息一致；仅临时管理员镜像解压。`.docx` 往返计数和 PDF 结果及可复现步骤见[格式原型记录](../../app/prototypes/document-format-probe/README.md)。
- veraPDF 1.30.4 CLI（官方临时归档；GPL-3.0/MPL-2.0 工具许可）仅用于核查 PDF/UA-1 样例规则，不随产品分发。自动检查通过不替代屏幕阅读器用户体验测试。
- `PdfPig` v0.1.16 发布于 2026-08-22，NuGet 标注 Apache-2.0；仓库/固定提交见下方链接。当前只作为 .NET 实验提取器，不加入 C++ 应用；提取结果段落边界不足，字符数与 pypdf 不一致。
- 验证限制：开发机仍无 Microsoft Word、Final Draft/Fade In；DOCX 互操作只证明 LibreOffice 对合成输入的处理。当时 FDX 仍无真实编辑器文件、PDF 尚无已选 C++ 产品依赖；后者由 2026-11-30 的 PDFium 验证及集成补足；PDF/UA 未做屏幕阅读器和人工视觉评估。

### 2026-11-30 原生 PDF 提取补充结论

- PDFium 原生构建与原型 CTest 2/2 通过，替代上节“无已验证 C++ 提取器”的旧状态；该原型步骤本身未交付产品导入，后续集成另记。固定版本的分发材料和支持边界已记录，不能把原型通过扩大为全量 PDF 支持。
- 重新用 LibreOffice Writer 26.8.3.1 导出原创 DOCX，将两页 PDF 存档并纳入 C++ 回归测试。检查发现页眉/页脚进入文本顺序，跨行标题和修订显示仍需人工校正，这些内容不能直接套用剧本语义结构。
- TASK-R002-016 整体保持部分完成，FDX/Word 等互操作和输出可访问性仍待验收；后续任务按下文分格式、分输入输出方向启动，不因某个读取原型通过而关闭整个任务。

### 格式实现启动条件（2026-11-30）

原先把全部格式挂在一个总门槛下，会让已验证的读取路线等待无关的输出或其他格式。现按格式和导入/导出方向判定启动条件；这只调整实施依赖，不删除需求、不减少验收场景，也不把原型当作产品支持。

| 子范围 | 当前结论 | 可启动工作 / 仍需满足的条件 |
|---|---|---|
| 通用导入预览与校正（TASK-R002-013） | 已有可用 DOCX/PDF 原型输入，可开始 | 原件保留、候选范围、校正、损失说明及人工确认；具体格式仍逐项交付 |
| PDF 文本导入（TASK-R002-020） | 固定 PDFium 读取原型通过，可开始有限子范围 | 逐页校正、无文本页提示、失败/取消、原件持久保留与产品集成；不包括 OCR/解密 |
| DOCX 导入（TASK-R002-020） | 普通容器和正文结构读取原型通过，可开始有限子范围 | 保留修订和未知构造提示、原件及人工校正；未验证方言与 Word 兼容性继续列入最终验收 |
| Fountain 基础交换（TASK-R002-018） | 原生及独立解析器对照通过，有限子范围已接入 | 逐段类型建议/损失提示、注释排除、原件/草稿保留、所选版本输出；更多方言与真实编辑器 GUI 往返仍待验收 |
| FDX 交换（TASK-R002-018） | 自有原型通过基础测试，产品接入门槛未解除 | 10 段正文原生及标准库 XML 对照一致，扩展/备注默认排除；真实编辑器文件、完整扩展语义和往返损失证据仍缺，不得沿用 Fountain 的结论 |
| DOCX / PDF 模板与导出（TASK-R002-014） | 三模板有限输出原型已通过，基础产品流程已接入 | Qt XML/libzip 输出 DOCX，QPdfWriter/QTextLayout 输出阅读打印稿；三模板原生读回、Writer 往返及版本/字段选择有证据。Word、辅助技术及完整兼容性继续验收，PDF 不宣称符合 PDF/UA |

所有任务仍须满足其完整完成条件才能关闭；TASK-R002-016 保持部分完成。首次可用导入流程按上述已验证输入实施，其他目标格式仍保留在任务范围内。

### 2026-11-30 导入产品集成

- 已验证读取器移到 `app/src/documents/readers/`，独立原型回归和产品工作进程复用同一份源码；原型的通过范围不因此扩大。
- 产品使用 `SceneForgeDocumentWorker` 读取 DOCX/PDF，主进程通过临时结果文件接收候选，标准输出/错误不记录作品正文。每次仅启动一个读取任务，可取消，30 秒超时终止；进程隔离不等同安全沙箱，未验证任意解析器内部内存上限。
- 首条产品流程为选择现有剧集、逐段校正、确认后追加；保留原稿、原件及采用/排除记录。同日后续补齐从文档新建、分集建议与草稿恢复；其他格式、模板导出和辅助技术仍保留各自验收。
- 固定 libzip 1.12.1、zlib 1.4 与 PDFium 160.0.8179.0 现已加入工作进程构建；版本匹配与 Windows PDFium DLL SHA-256 在配置阶段检查。许可材料保存在 `app/licenses/documents/` 并复制到构建输出；安装包交付仍需与 Qt 运行时一起核查完整性。
- 原件快照确认时再次校验 SHA-256；目标剧集指纹变化时拒绝旧候选，用户可显式重新核对目标。SQLite v14 中导入记录和新增剧本/场次同事务提交；文件落盘后数据库失败时保留副本，不宣称跨文件系统/数据库原子事务。

### 2026-11-30 导入草稿与多集新建补充

- 读取完成后，候选进入资料库的独立草稿区，采用带版本的原子 JSON 清单和受控原件副本，不提前建立正式作品。恢复复核原件和稳定身份，重新要求总确认；保留原目标指纹，不能借恢复绕过过期检查。
- 明确集标题只生成建议，不判断人物或对白类型。标题前内容不丢弃；用户可命名、添加、移除空集及调整逐段归属。已有多集计划不被新建议静默覆盖，跨集段落不能直接合并。
- 新建作品在同卷临时目录准备原件及全部结构，再发布完整目录；每个导入保持稳定身份，恢复已提交记录只报告完成。既有作品仍单目标追加。该方案不宣称覆盖实际断电、卷空间耗尽或任意文件系统上的原子性。
- 草稿并发使用锁；正常退出前同步保存失败则阻止关闭。读取未完成和强制退出前未落盘修改不保证恢复。确认/放弃移除待恢复清单，原件缓存保守留存，自动清理尚未实现。

### 2026-11-30 原生模板输出与产品集成

- 输出路线使用现有 Qt Gui 与 libzip/zlib：DOCX 为 OOXML 正文和语义样式，PDF 按实际行布局并逐页绘制。独立原型与产品共用写入器，不依赖 Office、LibreOffice、Python 或 .NET 运行。
- 原型 CTest 1/1 通过；三模板各 209 段，200 个唯一标记按序各出现一次。真实 LibreOffice 26.8.3.1 完成 DOCX → ODT → DOCX → PDF，正文逐段相同，中文及末页保留。修复裁剪绘制与合成粗体产生的重复 PDF 文本层；输出页数不作为跨软件保真承诺。复现和局限见[输出验证记录](../../app/prototypes/document-output-probe/README.md)。
- 产品支持单集/全剧、逐集版本、三模板、字段选择和内容预览；未选备注/来源引用不进入输出快照。开始前核对快照，取消、超时或生成失败不发布目标文件；已有文件不覆盖。输出不改变作品数据库，schema 仍为 v14。
- 本次解除 TASK-R002-014 的有限模板/阅读打印输出实施门槛；TASK-R002-016 整体仍为部分完成。产品 PDF 没有 PDF/UA 或屏幕阅读器验收，先前 LibreOffice 合成样例的可访问性结果不能转移到该输出器。Microsoft Word、更多真实剧本和完整安装包继续验收。

### 2026-11-30 Fountain 基础交换

- 自有 C++20/Qt Core 实现基础语法读取与输出，无新增产品依赖。独立原型 CTest 1/1，原生往返与 fountain-js 1.2.4 的 11 段类型/显示文字对照通过；4 个正文锚点各一次。来源、固定包哈希、许可和复现见[Fountain 验证记录](../../app/prototypes/fountain-exchange-probe/README.md)。独立库不是实际编辑器 GUI，不能以该测试关闭全部互操作验收。
- 标题页、大纲、注释和删稿保留原文且默认排除；未闭合或与正文混合的隐藏语法必须人工整理。双人对白、强调、歌词、居中、场次号等损失按段提示，不能把基础语法解析当作无损导入。原件及审核记录走既有保存、恢复与资料包流程。
- 输出在确认前完成转换并展示实际文件文本；无法无损对应的类型降为带说明的动作段落。含隐藏标记的正文拒绝直接输出，可调整或选择 DOCX；所选语言/字段范围和过期预览校验保持一致。Fountain 分集大纲不等于自动恢复多集作品，完整结构移交仍用资料包。
- TASK-R002-018 的 Fountain 基础子范围已接入，FDX 仍未接入；两项总体验收以及 Word/辅助技术等既有边界继续保留。

### 2026-11-30 FDX 原型与验证边界

- 自有读取/输出实现仅由独立原型构建，现有 Qt Core 即可运行，无新增产品依赖。CTest 1/1（0.28 秒），原创扩展样例的双人对白完整读取，摘要/备注默认排除；10 段中英文正文通过原生往返和 Python 标准库 XML 对照。未知结构、裸文字、版本、DTD/实体及限额有保护。详见[FDX 原型记录](../../app/prototypes/fdx-exchange-probe/README.md)。
- 仅识别六类基础段落，样式/修订、场号、双人对白同步关系和未知扩展不能无损写回；输出的可读预览并非 XML 原文。尚无真实编辑器往返和辅助技术证据，FDX 未接入产品，TASK-R002-016/018 均不关闭。
- 用户明确不使用 Fade In 验证；已停止临时启动的试用版，清理下载包、解包目录/工具及此次产生的配置/缓存。未运行安装程序，没有有效兼容性结果。后续以现有工具、代码测试和格式样例推进，真实编辑器兼容性待验收，不将该软件作为开发或产品依赖。

### 参考资料

- [Fountain 官方语法说明](https://fountain.io/syntax/)；本次访问：2026-11-28。该页面描述语法而非某个应用的完整往返兼容保证。
- [ECMA-376 Office Open XML 文件格式](https://ecma-international.org/publications-and-standards/standards/ecma-376/)；页面列出的最新版本为第 5 版，Open Packaging Conventions 为 2021 年版；本次访问：2026-11-28。
- [Qt 6.11 QPdfDocument](https://doc.qt.io/qt-6.11/qpdfdocument.html)、[Qt PDF 模块](https://doc.qt.io/qt-6.11/qtpdf-index.html)、[Qt 6.11 QPdfWriter](https://doc.qt.io/qt-6.11/qpdfwriter.html) 和 [Qt 使用的第三方许可清单](https://doc.qt.io/qt-6.11/licenses-used-in-qt.html)；本次访问：2026-11-28。在线文档为 Qt 6.11.3，开发机安装为 Qt 6.11.2。
- [`screenplay-tools` 源码与 MIT 许可](https://github.com/wildwinter/screenplay-tools/tree/d0bd5587d5bbe395b12ccda2bb277ce93cf4e0a6)；提交与测试结果见上述记录。
- [libzip 发布页](https://github.com/nih-at/libzip/releases/tag/v1.12.1)与 [BSD 3-Clause 许可文本](https://github.com/nih-at/libzip/blob/v1.12.1/LICENSE)；本次核对：2026-11-28。
- [zlib v1.4 发布页](https://github.com/madler/zlib/releases/tag/v1.4)与 [zlib license](https://github.com/madler/zlib/blob/v1.4/LICENSE)；本次核对：2026-11-28。
- [LibreOffice 官方下载页](https://www.libreoffice.org/download/download-libreoffice/)与[许可证说明](https://www.libreoffice.org/about-us/licenses/)；2026-11-29 使用官方 26.8.3.1 Windows x64 安装包，仅作临时镜像互操作测试。
- [veraPDF 官方软件页](https://verapdf.org/software/)；临时测试 CLI 1.30.4，仅用于 PDF/UA-1 规则验证，不作为产品依赖。
- [`PdfPig` v0.1.16 NuGet 包](https://www.nuget.org/packages/PdfPig/0.1.16)与[发布记录](https://github.com/UglyToad/PdfPig/releases/tag/v0.1.16)；Apache-2.0，作为 .NET 抽取比较工具，不选作产品 C++ 依赖。
- [Open FDX Toolkit 的公开样例](https://github.com/sfingali/open-fdx-toolkit/tree/main/tests/fixtures)仅作为 FDX XML 结构的社区观察来源；其项目声明格式知识经反向分析获得，不视为 Final Draft 官方规范或背书。本次访问：2026-11-28。
- [PDFium 固定社区构建发布页](https://github.com/bblanchon/pdfium-binaries/releases/tag/chromium/8179)与[原生文本 API](https://pdfium.googlesource.com/pdfium/+/refs/heads/chromium/8179/public/fpdf_text.h)；2026-11-30 核对并运行。发行许可以已核验归档内的根 LICENSE 和 licenses 全目录为准。

### RFC-002 最终收尾边界（2026-11-30）

本轮使用已固定的 Qt/libzip/zlib/PDFium 依赖，未新增产品第三方库。公开 Word 元数据 DOCX 样例仅作为测试资料，来源、哈希和 MIT 许可已存档；不代表本机 Word 验证。FDX 基础接入依据上文公开样例及独立往返结果，完整扩展语义保持有限支持。

存储 schema v19 保存参考图片来源和授权。新增隔离测试以真实子进程终止检验未提交事务回滚与失效锁恢复；60 集/4800 段和 32 MiB 媒体完成有界备份恢复。没有对用户磁盘做容量耗尽，也没有模拟系统崩溃或物理断电；这些不能改写为已通过。

验收中的“实现完成”“自动化通过”“外部 GUI/辅助技术验证”分别记录在 [收尾检查](../../specs/002-story-and-script/closure.md)，不以测试总数替代缺少环境的验收项。遵守用户要求，本轮未安装、下载或启动 Fade In。
