---
title: 镜造（SceneForge）技术架构总览
doc_id: DEV-001
version: 0.21-draft
date_created: 2026-11-27
last_updated: 2026-11-30
status: discussion-draft
---

# 镜造（SceneForge）技术架构总览

## 1. 架构目标

架构需要支持本地优先的作品管理、可替换的 AI 服务、异步媒体任务和逐步扩大的创作能力。首阶段不应依赖在线服务才能打开作品、编辑内容或导出本地资料。

建议采用**模块化单体桌面应用**：一个 Qt 桌面程序按业务模块划分边界；DOCX/PDF 读取与输出分别使用独立的本机文档进程；耗时媒体操作由独立 FFmpeg 子进程承担；云端 AI 请求通过网络适配器发送；用户可选的本地推理服务保持进程外。当前不引入服务端账户系统或微服务架构。

文档导入模块位于 `app/src/documents/`：读取器只负责格式解析，工作进程负责输出有界候选文件，导入控制器负责进程生命周期/取消/超时，审核模型负责逐段校正；`documentimportplan` 负责分集计划，`documentimportdrafts` 协调暂存生命周期与锁，`importdraftstore` 保存和恢复候选。原件归档与正式导入记录持久化分别由独立文件承担。作品模块的 `scriptimportapplier` 校验目标指纹并构建追加草稿，`projectcontrollerimports` 协调原件保存与数据库提交；`projectimportcreator` 在同卷临时目录准备完整新作品后发布。QML 只调用这些入口，不直接解析文档或写入数据库。

剧本输出复用同一文档模块：`projectcontrollerexports` 提供逐集版本选择入口，`scriptexportbuilder` 只从所选内容构建只读快照；`exportdocument` 校验快照结构与限额。`documentexportcontroller` 负责预览确认、导出前快照复核、独立进程取消/超时；`writers` 分别写出 DOCX 和 PDF，`exportfilepublisher` 负责目标目录临时文件与不覆盖发布。`SceneForgeExportWorker` 只接收本次快照，不读取作品数据库，不调用外部 AI；当前一次运行一个导出任务，退出时取消，未实现持久任务恢复。QML 只展示选择、预览和状态。

Fountain 基础交换复用文档进程与审核模型：`readers/fountainreader` 只生成有界、待确认的类型建议，逐段附带转换说明及默认采用范围；注释/删稿不能直接写入正式内容。`writers/fountainwriter` 的同一转换函数同时用于主进程预览与工作进程输出，预览文字与文件一致。外部 fountain-js 仅验证原型，不参与应用构建或运行；FDX 未接入。

## 2. 技术基线

| 领域 | 方案 |
|---|---|
| 桌面与界面 | Qt 6、QML/Qt Quick、Qt Quick Controls |
| 原生逻辑 | C++20；领域规则和应用用例由 C++ 管理，QML 负责呈现、输入和导航 |
| 构建 | CMake；依赖版本固定并审查许可证 |
| 项目元数据 | 暂定每个作品使用独立 SQLite 数据库；大型媒体文件放在作品目录的文件系统中。目录布局尚待原型验证和确认 |
| 媒体探测/抽帧/基础预览 | 探测和抽帧首阶段以受控的 ffprobe/FFmpeg 命令行子进程执行；只读预览后端在阶段 0 验证后确定 |
| AI 服务 | 按文本、图片、视频、音频等能力定义适配器；首阶段实现文本和图片能力 |
| 工作模式 | 单机本地项目；联网仅用于用户选择的云端生成或后续显式在线能力 |

Qt 文档推荐通过 CMake 构建 Qt 应用，并提供 Qt Quick 应用打包说明。具体 Qt 最低版本和 Windows 工具链在基础验证阶段锁定，不在需求讨论阶段虚构版本号。

## 3. 依赖方向

```mermaid
flowchart TD
    QML[QML / Qt Quick 界面]
    PM[表现层模型与导航]
    APP[应用用例与任务协调]
    DOMAIN[领域模块]
    PORTS[能力端口]
    ADAPTERS[基础设施适配器]
    DB[(SQLite 作品数据库)]
    FS[(作品目录与素材文件)]
    AI[本地/云端 AI 服务]
    FF[ffprobe / FFmpeg 子进程]

    QML --> PM --> APP --> DOMAIN --> PORTS
    ADAPTERS --> PORTS
    ADAPTERS --> DB
    ADAPTERS --> FS
    ADAPTERS --> AI
    ADAPTERS --> FF
```

依赖从界面向应用和领域规则流动。领域模型不得直接依赖 QML、SQLite、HTTP、FFmpeg 命令或某一家 AI 服务。应用层通过端口调用存储、生成服务、文档格式和媒体工具适配器。

QML 不直接读写数据库、不组装 AI 提示词、不启动外部进程，也不包含作品状态转换规则。C++ 表现模型只暴露界面需要的属性、列表和命令；所有能改变作品正式状态的操作由应用用例校验。

## 4. 业务模块

下列模块覆盖完整产品目标；Video Generation 计划在阶段 2 交付，Voice & Sound 与 Subtitles & Localization 计划在阶段 3 交付，Editing 计划在阶段 4–5 逐步交付。AI Tasks 负责通用任务生命周期和服务调用，不取代这些领域模块对内容、版本和授权状态的管理。

| 模块 | 职责 | 主要依赖 |
|---|---|---|
| Workspace | 资料库目录选择、作品列表、新建/复制/归档/删除、工作区可用状态 | 项目存储 |
| Project | 作品、剧集、保存状态、版本和恢复 | 存储、历史 |
| Story Bible | 角色、地点、道具、故事规则、确定性状态及连续性关系；设定变化形成可审阅的影响线索 | Project、Script、Assets |
| Script | 故事简报、故事大纲、剧本结构、版本比较、剧本格式导入导出 | Bible、文档适配器 |
| Storyboard | 场次、镜头、镜头关系、时间预算、视觉参考 | Script、Bible、Assets |
| Video Generation | 视频/动画镜头的生成输入、候选版本、服务限制和生成后连续性审核 | Storyboard、Bible、Assets、AI Tasks |
| Voice & Sound | 角色声音设定、对白/声音资产关联、授权状态、试听和口型任务关系 | Script、Storyboard、Assets & Rights、AI Tasks |
| Subtitles & Localization | 字幕草案与编辑、译文版本、术语维护和双语关联 | Script、Voice & Sound、Storyboard、Assets |
| Assets & Rights | 原始素材、候选素材、派生素材、来源、授权和引用关系 | 存储 |
| AI Tasks | 按任务选择服务、整理上下文、请求确认、排队、取消、候选预览和任务记录 | Settings、AI Provider、Assets、Bible、Script、Storyboard |
| Media Tools | 媒体探测、抽帧、预览副本和任务状态 | FFmpeg Adapter、Assets |
| Checks | 一致性、内容质量、设定变化影响和授权/来源风险的定位和状态；读取业务事实并生成检查结果，不修改被检查内容 | Project、Story Bible、Script、Storyboard、Assets & Rights、AI Tasks、Media Tools、Voice & Sound、Subtitles & Localization、Editing |
| Delivery | 首阶段剧本、分镜、参考图和资料包交付；后续成片、字幕、声音、语言版本和发布预设交付 | Script、Storyboard、Video Generation、Voice & Sound、Subtitles & Localization、Assets、Checks、Media Engine |
| Settings | 资料库目录、AI 服务配置、默认能力路由、显示和导出偏好；保存服务配置并管理凭据引用，不执行生成任务 | 本地设置、系统密钥库 |
| Editing | 多轨时间线、剪辑操作、效果、声音后期和成片导出 | Video Generation、Voice & Sound、Subtitles & Localization、Timeline Model、Media Engine |

模块通过明确的应用服务交互；不得用全局可变对象共享作品内容。跨模块引用使用稳定 ID，而不是依赖界面行号或显示名称。

当前设定变化线索由 `StoryImpactAnalyzer` 对比保存前后的创作圣经，并在结构化剧本文本中检索设定名称、条目描述及其他变更字段的字面内容；如果已修改的旧描述或字段值仍出现在剧本段落中，会提示可能与新设定不一致。该结果只是人工复核线索，不等于语义冲突判定；无法定位及尚未交付的视觉对象必须显示为未能判定。影响记录由作品存储层持久化，检查本身不重写剧本或素材。完整的场次、镜头及视觉参考关系仍按 RFC-003 的对象和验收要求实现。

## 5. 程序和任务边界

桌面主程序负责窗口、作品状态、任务调度和交互。长时间任务不得在界面线程运行：网络请求通过异步网络层处理；CPU 工作进入受限线程池；ffprobe/FFmpeg 作为可监控、可取消的子进程运行。

资料包创建范围检查、恢复清单预览、创建、移除范围检查、移除前完整备份、确认后的移除、复制作品与恢复共用 `projectpackagejob` 后台执行器，控制器保证这些任务互斥。资料包只读范围检查输入为作品身份与内容选项快照，结果回到界面线程后再核对作品、保存状态与目标目录，不创建输出。创建输入为作品身份、已确认的范围、预览标记及目标路径；恢复输入为已确认的路径、名称、清单摘要和副本身份。工作线程通过资料包服务读写自己的文件与 SQLite 连接，不读取或修改界面线程中的作品仓库。分块进度通过排队通知回到界面；创建完成保留当前作品，恢复后的资料库切换在界面线程执行。打包期间作品内容变化会请求取消旧任务，保留用户修改并要求重新预览。

作品复制由 `projectcontrollerduplicate` 固定已关闭作品的路径与资料库，后台持有源作品锁，生成完整持久文件快照，再恢复为独立副本。中间包完成后仍可取消，只有最终副本发布时跨过不可取消边界；身份重写和取消归档在发布前的临时数据库内完成，不对已经可见的副本再执行失败回滚。源作品保留，成功只刷新列表、不打开副本。清理失败显示残留位置；副本已发布但临时资料清理失败时报告成功及清理提示，不误报整次复制失败。复制窗口支持进度、取消、失败重试和键盘操作，退出主窗口先请求取消并等待真实结果。

取消与最终目录发布通过原子门槛协调，发布开始后以实际结果为准。窗口退出先请求取消、等待结果，任务对象销毁时等待工作线程停止，不使用强制终止。范围检查可在界面接收结果前取消，取消或输入变化后丢弃迟到结果，重新检查后仍须人工确认才能创建。移除前备份由 `projectcontrollerremoval` 固定移除预览、资料库和输出位置，再由后台线程持有独立作品仓库及锁，生成完整持久文件包。开始与发布前重新核对移除范围，完成后只提供备份路径，绝不自动移除作品。失败或取消后须重试备份或重新核对范围；关闭窗口会废弃旧移除确认。移除范围检查固定资料库和作品路径，由后台线程取得作品锁后扫描目录和核验数据库；界面接收时重核上下文与路径，取消或关闭后丢弃旧结果，不恢复旧勾选。恢复清单预览由 `projectpackagerestorepreview` 根据不可变路径和名称构建范围；界面接收后复核上下文和位置，不生成副本，恢复仍需人工确认。确认后的最终范围复核和系统回收站操作也已后台化，使用原子门槛决定取消或进入系统操作，进入后等待实际结果，禁止强杀线程。检查前保存草稿及旧内部同步入口仍未后台化；资料包任务尚未持久化，不支持暂停续传或重启续作。

任务统一提供任务 ID、所属作品、能力类型、状态、进度、可取消标记、输入范围、错误类别和产生的资产 ID。当前文本 AI 任务已持久化任务 ID、目标、服务配置快照、上下文清单、请求正文、候选、用量与错误；凭据不进入作品数据库。应用重开时，执行中的任务被标记为中断且结果未知，之后只能在用户复核后建立新的尝试。

当前已交付的文本任务状态包括待发送确认、执行中、成功、失败、已取消、中断、已采纳和已拒绝。发送前可查看及编辑完整请求；故事或剧本候选经人工确认后才写入；创作圣经可对多个建议条目逐项勾选，正式写入时保持为暂定或待决定。当前剧本任务仍只有一次文本响应，尚无部分采用/合并和多响应比较；通用任务队列、媒体任务进度、部分成功和生成资产 ID 仍待后续能力实现。请求正文及候选会保存在作品数据库，目前没有独立清理或保留期设置。

## 6. 源码组织

```text
app/
  src/
    main.cpp
    project/            # 作品、剧本、创作圣经、质量分析和设定影响分析
    platform/           # 跨功能的平台能力，例如路径校验
  qml/                  # Qt Quick 界面
  tests/                # 按能力组织的自动化测试
  prototypes/           # 有明确验证用途的独立原型
```

当前源码按功能模块组织：作品相关实现集中在 `src/project/`，避免同一功能的文件散落在多个通用分层目录；平台相关能力只有在跨功能复用时才单独放置。作品生命周期的复制、归档和移除范围确认由 `ProjectLifecycleService` 负责，资料包创建与恢复由 `ProjectPackageService` 负责，数据库读写和迁移由 `ProjectRepository` 负责。随着功能增多，可逐步增加 `script/`、`storyboard/`、`media/`、`ai/` 和 `export/` 等功能模块。目录划分不替代文件和类的单一职责，也不要求每个功能一开始就建立完整目录树。

## 7. 质量属性

- **离线**：项目打开、文本编辑、分镜编辑、已有素材查看和本地资料导出不访问网络。
- **数据安全**：保存采用数据库事务；大文件先写入临时路径，校验后再登记为可用资产；失败不能破坏源文件。
- **响应性**：QML 主线程只做呈现工作；缩略图和列表采用分页/按需加载，避免一次载入整个作品媒体。
- **恢复能力**：任务失败只影响当前任务；版本恢复写入新版本，不覆盖历史。
- **可替换性**：AI、文档格式、媒体探测和未来剪辑引擎均有适配边界。
- **可访问性**：按 RFC-001 的 WCAG 2.2 AA 目标验收实际已交付的核心流程；逐项记录满足、未满足或不适用状态及理由，覆盖键盘与可见焦点、对比度与非颜色状态、辅助技术名称/状态和放大显示。分镜画布、时间线和字幕编辑等复杂区域不能默认排除，后续阶段必须分别复核新增流程。
- **可诊断性**：日志按任务 ID 关联；不记录密钥，不默认记录完整私密提示词或素材内容。

## 8. 安全和隐私边界

API 密钥保存在操作系统密钥存储中，作品数据库只保存凭据引用。Windows 首发使用 Windows Credential Manager 或 DPAPI 能力；将来支持 macOS/Linux 时分别使用系统密钥库。任何服务请求前，界面显示服务、发送内容范围和已知数据处理信息；用户可移除上下文或取消。

本地生成服务只在明确配置为本机地址时标记为本地路径。用户填写远端局域网/公网地址时，应按网络服务处理并说明数据会离开本机。应用不得自动上传整个作品目录。

## 9. 验证要求

- 单元测试覆盖领域状态转换、版本规则、上下文选择和候选确认。
- 存储集成测试覆盖自动保存、事务中断、迁移、恢复、磁盘只读和空间不足。
- AI 适配器契约测试使用模拟服务验证结构化响应、取消、超时、限流和部分结果。
- 媒体集成测试使用许可明确的小型图片/视频/音频样例验证探测、抽帧、只读预览、失败和取消；预览后端不支持的素材必须显示具体限制。
- QML 测试覆盖键盘路径、缩放、焦点、空状态、错误状态和大列表行为。
- 打包测试在干净的 Windows 10/11 虚拟机验证 QML 插件、媒体运行时和缺失依赖提示。

## 10. 官方技术参考

- [Qt QML](https://doc.qt.io/qt-6/qtqml-index.html)、[Qt Quick Controls](https://doc.qt.io/qt-6/qtquickcontrols-index.html)、[Qt Quick 部署](https://doc.qt.io/qt-6/qtquick-deployment.html)
- [Qt CMake 入门](https://doc.qt.io/qt-6/cmake-get-started.html)
- [Qt LGPL/GPL 义务](https://www.qt.io/licensing/open-source-lgpl-obligations)
- [SQLite 使用场景](https://www.sqlite.org/whentouse.html) 与 [WAL 模式限制](https://www.sqlite.org/wal.html)
- [Windows CryptProtectData](https://learn.microsoft.com/en-us/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata)
- [Windows 10 Home/Pro 生命周期](https://learn.microsoft.com/en-us/lifecycle/products/windows-10-home-and-pro)：常规支持于 2025-10-14 结束；兼容运行不等于该操作系统仍受微软安全支持。
