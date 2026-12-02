# Windows 原生文件窗口验证

本目录使用与产品相同的 QML 文件窗口、导入/导出控制器与工作进程，在真实 Windows 平台验证打开、取消、选择文件、保存及取消后的重试。恢复流程另验证目录选择、返回路径及后续恢复范围预览。全部作品和导出文件位于测试创建的临时目录；不使用用户资料库、不安装外部编辑器。

`NativeFileDialogDriver` 只查找当前测试进程中标题匹配的原生 `#32770` 窗口，向该窗口的文件名控件和确认/取消按钮发送消息，不使用全局鼠标或键盘注入。找不到原生窗口或明确的文件名控件时测试失败，不能以 Qt 非原生窗口代替通过。导入确认前检查没有创建作品，保存检查实际工作进程完成且返回目标 PDF。目录测试由 `currentFolder` 设置浏览位置，通过真实原生窗口确认并核对结果，未覆盖任意目录树的全部键盘导航。

需在交互式 Windows 会话单独运行，避免打断普通 offscreen CTest。先构建产品和测试，再在仓库根目录执行：

```powershell
$env:PATH = '<Qt 前缀>/bin;<MinGW>/bin;' + $env:PATH
$env:QT_QPA_PLATFORM = 'windows'
& ./app/build/ProjectUiTests.exe -input ./app/tests/native -o ./app/build/native-dialog-results.txt,txt
```

控件名称、焦点和勾选状态另由 offscreen 的 `ImportStructureWorkflow` 通过 `QAccessible` 实际接口核对；原生窗口测试和 Qt 接口测试均不等同完整屏幕阅读器朗读体验验收。

## Windows 辅助技术接口

`WindowsAccessibility` 使用 `NativeAccessibilityProbe` 异步启动独立 PowerShell 客户端，经系统 UI Automation 查询当前测试进程的窗口。检查中文名称、Edit/ComboBox 类型、可聚焦与当前焦点、用户消息可编辑和系统指令只读；密码字段按 `IsPassword` 与关联标签定位，并验证客户端不查询密钥值。其他测试字段的值仅用于验证文本/只读行为；不发送 AI 请求。仅遍历当前测试进程，不发送全局按键或修改系统配置。查询缺失、超时或客户端失败会导致测试失败。

`read-accessibility.ps1` 使用 Windows 自带 .NET UIAutomationClient/Types，无新增安装依赖。Qt 主线程在查询期间继续处理事件，避免跨进程辅助技术调用被阻塞。独立查询是 Windows 系统接口证据，仍不代替讲述人/NVDA 的实际阅读顺序与朗读体验。

在上述命令前设置 `$env:QT_SCALE_FACTOR = '1.5'` 可复现本轮原生窗口和系统接口共 9 项通过的运行。主创作与 AI 键盘/只读/焦点滚动的 150% 缩放专项：

```powershell
& ./app/build/ProjectUiTests.exe -input ./app/tests/qml/tst_creationaccessibility.qml -o ./app/build/creation-accessibility-scaled-results.txt,txt
```

运行仍需 `QT_QPA_PLATFORM=windows` 及所需运行库路径。该专项 6 项包含 4 个业务用例和初始化/清理。完整人工流程见 [外部验收执行单](../../../specs/002-story-and-script/external-acceptance.md)。
