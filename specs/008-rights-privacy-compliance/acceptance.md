# RFC-008 实施与验收记录

日期：2026-12-15。环境：Windows 11、Qt 6.11.2、MinGW 13.1、Release、完整 FFmpeg/MLT/OpenCV/PDFium/libzip 构建。工作区为 `D:/MyCode/SceneForge`，保留 RFC-007 原有未提交修改。

**RFC-008 的 57 条软件需求已实现，41 条 AC 工程验收通过，TASK-R008-001–012 已关闭。** 真人听读、具体服务账户条款及公开发行法律条件未被记作通过；这些条件与本 RFC 软件验收的区分、原记录及变更理由见 [完成口径](completion-scope.md)。 本记录以真实日志为准；外部服务没有接收测试作品内容。全部自动化使用本机临时作品、合成媒体或已注明来源的官方测试图片。

## 本轮最终补验

| 验证 | 实际结果 |
|---|---|
| 最终全部目标构建 | 所有目标成功，含资源迁移和私有运行库修复；进度文件修复后又重建受影响产品和测试目标；`completion-all-build.txt` |
| 完整界面回归 | 488/488 通过，0 失败、0 跳过，996.581 秒；`ui-complete-rerun.txt` |
| 核心全量与复验 | 157 项执行，156 通过、1 项 `SequenceEngineVideoTests` 在并发运行中超时，1504.72 秒；该项结束其他工作负载后单独复验 1/1 通过，150.23 秒。原超时日志保留，不宣称全量同次零失败 |
| 独立包功能回归 | 仅 Windows 系统 PATH、清除 Qt/QML 开发路径；来源权利 6、隐私 5、风险 3、资料包 8、成片 14，共 36/36，0 失败/跳过；测试自动拒绝外网，使用临时作品 |
| 实际主程序迁移启动 | 主程序已加载打包目录中的 Qt DLL，QML 主窗口加载成功；修复 `/qt/qml` 资源路径，避免依赖构建目录的 qmldir |
| Windows 进度文件并发 | 重复输出发现读进度文件时偶发阻止原子替换；已加入有界重试，取消和持续写入失败仍正确终止。确定性的短暂/持续读取锁回归及修复后的独立包全流程分别复验，保留失败日志 |
| 私有媒体进程 | 补齐 media-probe 的 Qt/MinGW 运行库，各工作进程使用私有 qt.conf；修复前的独立包媒体失败日志保留 |
| 完整依赖与清单 | 14 个 EXE、183 个 DLL 无未解析依赖；逐 EXE 检查所在目录能自行解析运行库。2434 个文件 SHA-256 全部核对，约 1.36 GB（不含清单自身） |
| 许可资料 | 包内保留文档/FFmpeg/MLT/OpenCV/C2PA 许可，Qt 模块及源码 SBOM、Qt 许可文本和编译器运行库声明；没有声称公开发行法律批准 |
| 实际读屏尝试 | 官方签名有效的 NVDA 2026.3.2 已启动并初始化；扩展 Windows UIA 流程 3/3 通过。合成器音量为 0，日志没有可靠覆盖目标控件的朗读，真人听读仍未验证；未将其算作听读通过 |

可直接运行 `app/build/rfc008-portable-final/SceneForge.exe`。可复现打包与验证命令见 [工具说明](../../app/tools/README.md)。运行包、原失败包和历史日志均保留；工作区没有提交、发布或上传用户作品。完整界面和核心是本轮基线；最后的进度文件修复另用确定性锁回归及完整独立包 36 项验证，没有将旧全量结果称为修复后的重新全量运行。

## 前轮验证记录

| 验证 | 结果 |
|---|---|
| 全部目标正式构建 | 最终全部目标成功，包含最后的来源去重与资料包兼容性修复；日志 final-link.txt |
| 核心 CTest | 157 项全部执行：156 通过、1 失败，1267.80 秒；唯一失败是旧 schema 资料包的字幕表兼容问题，已修复；最终受影响核心回归 9/9 通过，27.23 秒。原始失败日志保留 |
| 完整 QML 回归 | 首轮 487 通过、1 失败、0 跳过；唯一失败为新增服务资料测试的动态控件定位，修正后该流程 3/3 通过；不把原始失败日志改成通过 |
| 最终成片输出专项 | 14/14 通过，0 跳过，109.260 秒；真实 MP4、ProRes MOV、DNxHR MOV 标识写入与独立回读，AI 来源分类、必需不可忽略、可选不添加、取消、不覆盖、音频及图像提取来源；日志 sequenceexport-latest.txt |
| Windows UI Automation，Qt 100% | 3/3 通过：来源、风险、发送记录；名称、类型、可编辑/只读、可聚焦、视口和 Tab 切换 |
| Windows UI Automation，Qt 150% | 3/3 通过，同一组原生系统接口检查；截图已检查 |
| 最终界面定向回归 | 权利 6、隐私 5、风险 3、资料包 8，共 22/22 通过；AI 来源标识另 3/3 通过 |
| 标识独立外部工具回读 | 对保留的三种格式用 ffprobe 再次读取自定义字段并核对文件 SHA-256，ffmpeg 解码帧截图；全部通过 |
| C2PA 安装规则 | cmake install 到独立目录成功，固定可执行文件 SHA-256、Apache/MIT 许可证和 SBOM 路径核对通过；此项不等同完整安装包 |
| 资料包和失败导入定向回归 | VisualAssetTests / TrustPackageTests / DialogueMediaLinkTests，3/3 通过；最终 9 项又覆盖同字节不同衍生来源保留、同来源去重 |
| C2PA | 官方图片签名和文件绑定验证、测试证书不当作可信、篡改拒绝、重编码丢失、取消，以及真实导入 UI 均通过 |

工作日志位于 `app/build/rfc008-evidence/`，最终日志的固定副本位于 [evidence/](evidence/)。[机器可读回执](validation-receipt.json) 记录源码、日志和实际输出 SHA-256，避免将后续工作树变化误当作本轮已测内容。QtTest 统计包含初始化、清理和数据驱动行，不等同需求数量。全量执行中的两个失败分别修复并定向复验；没有伪称原始全量日志零失败，也没有覆盖失败证据。

## 41 条 AC 对账

下表的实现与本机可核验行为已完成对账。补充真人听读、服务承诺和发行核对见 [补充核对表](manual-acceptance.md)，不以本表代替这些外部结果。规范没有 AC-TRUST-037。

| AC-TRUST | 实现与证据入口 |
|---|---|
| 001 | AiSettingsTests、AiTextAdapterTests、文本/图像/视频生成 UI：首次显示服务与资料、明确授权；每个服务独立 |
| 002 | ProjectWorkflow 生成预览、AiImageGenerationTests、AiVideoGenerationControllerTests：本次实际正文及素材范围 |
| 003 | 生成控制器及 QML 取消、候选采纳测试：未确认不发送，不改变正式作品 |
| 004 | TrustRightsTests::domain：同一音乐被两个成片引用，递归定位所有成片和作品；交付汇总显示来源 |
| 005 | trustassessment、TrustRiskTests、服务资料/交付 UI：服务权利条款未知保持待确认，不保证商用 |
| 006 | VoiceAuthorizationTests：无有效授权不能通过生成许可；当前只提供枚举的本机语音，不提供克隆模型创建，记录授权不会创建克隆档案 |
| 007 | SequenceExportWorkflow::test_requiredFileLabelsWrittenAndReadBack：必需标识不能忽略，关闭图卡/字幕仍实际写入 |
| 008 | TrustRiskTests、TrustRiskWorkflow：忽略须理由、旧依据与决定追加保存，可导出检查报告 |
| 009 | TrustRightsTests 凭证损失评估、SequenceExportWorkflow：预览定位受影响源，实际输出可独立检查 |
| 010 | TrustPackageTests、TrustRightsWorkflow：userDeclaration / systemObserved / systemVerifiedRights=false 明确区分 |
| 011 | ProjectStorageTests、ProjectWorkflow：本地作品创建、编辑、保存、重开不依赖外部服务 |
| 012 | AiSettingsTests、生成预览及本机语音测试：loopback 与本机后端明确显示本地范围 |
| 013 | AiSettingsTests、各生成控制器授权快照测试：撤销、切换服务及变更条款后旧授权失效 |
| 014 | ContentCredentialTests、TrustRightsWorkflow::test_importedCredentialClaimsAndOfflineCheck：官方 C.jpg 导入、声明、签名/绑定/信任分别展示 |
| 015 | AiSettingsTests::verifyServiceDisclosure：未知、字段不完整、过期、核对日期、授权指纹失效；服务资料界面持久化 |
| 016 | PrivacyRecordsTests、PrivacyRecordsWorkflow：作品发送记录含服务、用途、发送尝试时间、正文/指令/素材范围 |
| 017 | PrivacyRecordsTests、PrivacyRecordsWorkflow、作品删除预览：列明本地范围和删除渠道未知，显式确认，失败回滚，视频整批清理 |
| 018 | TrustRightsTests::lifecycle、TrustRightsWorkflow：全部权利字段、五种状态、持久化与重开 |
| 019 | TrustRightsTests::domain、交付 rightsSummary：过期/受限来源和镜头/成片引用可定位 |
| 020 | trustassessment、权利窗口和包报告：用户声明、系统记录、未知服务条款分开，没有权利保证 |
| 021 | SequenceExportWorkflow 提取帧/声音重导入；翻译版本、对白和字幕关联；剪辑、混音和人工补充来源递归追踪 |
| 022 | VoiceAuthorizationTests 用途/期限/撤销与 scopeDigest；TrustRiskTests::voicesAndFonts 将影响加入成片摘要 |
| 023 | trustprovenance、TrustRightsWorkflow、PrivacyRecordsTests：已采用生成内容、辅助修改、用户声明人工及未知；服务/时间可追溯 |
| 024 | SequenceExportWorkflow：MP4 / ProRes / DNxHR 可见提示绘入帧、文件内字段独立回读；凭证状态另报 |
| 025 | SequenceExportWorkflow::test_completeExportIndependentDecodeProvenanceAndNoOverwrite：可选项不添加，字段为空且状态 optional_omitted |
| 026 | ContentCredentialTests 重编码官方图片；TrustRightsTests 检查可见提示不会把源凭证损失改成保留 |
| 027 | TrustRiskTests / TrustRiskWorkflow：按脚本/画面/声音/字幕/授权/来源类别展示依据、影响、定位、处理与性质 |
| 028 | TrustRiskTests / TrustRiskWorkflow：新增/调整规则、来源/版本/日期、重查；普通风险不阻断编辑或输出 |
| 029 | TrustRightsTests、VoiceAuthorizationTests、SequenceFormatTests：来源/授权改变使摘要和交付结论失效，反向引用可见 |
| 030 | TrustPackageTests、ProjectPackage 系列：三个报告开关独立，排除正文/备注/声音/版本后不带入混合历史，恢复资料可编辑 |
| 031 | ProjectPackage/RestorePreview/Lifecycle 系列及 UI：备份/恢复/删除前显示作品、目标位置、范围及覆盖影响 |
| 032 | assessTrustLabels、SequenceFormatTests：仅当前所选地区/平台/版本，不保证其他发布场景 |
| 033 | TrustRiskTests：忽略/已处理需理由、过期决定拒绝、重查重开问题、正式内容不被改写 |
| 034 | 风险窗口、报告与标识说明明确最终判断边界；没有调用模型却伪称模型判定 |
| 035 | trust_generation / trust_change / trust_rights / trust_ack / trust_credential 和 delivery_review 追加历史，稳定对象 ID、时间、版本与平台依据 |
| 036 | 无外部服务配置的 ProjectWorkflow、SequencePreview/Export 测试完成本机编辑、已有媒体预览和实际成片输出 |
| 038 | TrustRightsTests / TrustRightsWorkflow：限制、证明备注与其他字段完整，用户填写不标为系统验证 |
| 039 | TrustRightsTests 五状态验证、到期覆盖确认、交付汇总、全部已知引用 |
| 040 | VoiceAuthorizationTests / SpeechGenerationTests / VoiceSelectionTests：授权资料与合成声音分开；当前不提供克隆或身份模仿后端，未知声音身份被拒绝，可选择枚举的本机声音 |
| 041 | 固定网信办官方规则依据，身份/委托/服务关系无法获知时为 undetermined；用户交付约定与法律判断分开 |
| 042 | SequenceFormatTests::deliveryReviewHistory / deliverySourceInvalidation：地区、平台、类型、版本、来源变化失效，旧历史保留且不复活 |

## 已知边界

- 标识文件字段是 SceneForge 自定义来源记录，未宣称 GB 45438 国标认证。中国规则及其他未知发布规则的法律适用仍显示无法判定，这属于规范要求的不确定性处理。
- C2PA 当前验证嵌入凭证，不联网获取远程清单、撤销状态或信任列表。官方样例使用测试证书，签名通过不表示证书受信，也不表示画面事实或授权属实。
- UI Automation、Qt 缩放及实际 NVDA 进程测试均保留证据；没有把它们记作 Windows 显示设置变化或真人听读通过。
- 服务资料由用户登记，本轮没有替用户接受某服务真实条款或发送其作品，也不证明服务端删除、保留或训练承诺被执行。
- 完整便携工程运行包及其私有依赖已验证，工具摘要、许可证及 SBOM 随包；公开发行、签名、对应源码及替换材料仍须发行方按实际方案落实。现有 RFC-006/007 自然素材、平台及人工验收不会由本次自动化结果代替。

## 复验命令

```powershell
$env:PATH='E:/Qt/6.11.2/mingw_64/bin;E:/Qt/Tools/mingw1310_64/bin;' + $env:PATH
cmake --build app/build/rfc007-full --parallel 4
ctest --test-dir app/build/rfc007-full --output-on-failure --parallel 4 -E '^ProjectUiTests$'
$env:QT_QPA_PLATFORM='offscreen'
& app/build/rfc007-full/ProjectUiTests.exe -o D:/MyCode/SceneForge/app/build/rfc008-evidence/project-ui-full.txt,txt
$env:QT_QPA_PLATFORM='windows'
$env:QT_SCALE_FACTOR='1.5' # 另一轮使用 1
& app/build/rfc007-full/ProjectUiTests.exe -input app/tests/native/tst_trustaccessibility.qml
```

源码/工具资料与操作说明见 [使用说明](usage.md)、[官方回执](official-source-receipts.json)、[C2PA 许可与版本](../../app/licenses/c2patool/README.md)。
