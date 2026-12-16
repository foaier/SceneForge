# Windows 便携工程包与 RFC-008 验收

`Deploy-Windows.ps1` 从完整 Release 构建制作新目录，拒绝覆盖已有包。它部署 Qt/QML、SQLite 插件、文档/媒体工作进程、固定 C2PA 工具和许可材料，保存逐文件 SHA-256 清单。需要已配置完整 FFmpeg/MLT/OpenCV/PDFium/C2PA 的构建；工作进程必须先完成构建，使其私有 Qt/编译器运行库到位。

```powershell
cmake --build app/build/rfc007-full --parallel 4
& app/tools/Deploy-Windows.ps1 `
  -BuildDirectory app/build/rfc007-full `
  -OutputDirectory app/build/new-portable-package `
  -QtDirectory E:/Qt/6.11.2/mingw_64 `
  -ToolchainDirectory E:/Qt/Tools/mingw1310_64 `
  -IncludeValidationHarness
```

`IncludeValidationHarness` 包含界面/C2PA 测试和原创/官方样例，用于工程验收；产品使用不需要测试程序。该选项另外部署 offscreen 平台插件，避免误用开发环境。

`Test-WindowsPortable.ps1` 首先核对清单，再清除开发 Qt/QML 路径、将 PATH 限于 Windows 系统目录。它检查真实主程序启动和所加载的 Qt DLL，运行固定 C2PA 工具验证，随后执行来源权利、隐私、风险、资料包和实际成片输出（共 36 项）。界面测试主动拒绝外网，作品使用临时资料库。日志分别保存到指定的新证据目录，失败返回非零。

```powershell
& app/tools/Test-WindowsPortable.ps1 `
  -BundleDirectory app/build/new-portable-package `
  -EvidenceDirectory app/build/new-portable-evidence
```

`Audit-WindowsRuntime.cmake` 解析全部 PE 导入和 Qt/MLT 动态模块，并分别检查每个可执行文件自身目录。不能用兄弟目录的 DLL 冒充子进程可加载的运行库；同名不同摘要、未解析项或非系统依赖逃出包目录都会失败。

```powershell
cmake -DBUNDLE=D:/MyCode/SceneForge/app/build/new-portable-package `
  -DOBJDUMP=E:/Qt/Tools/mingw1310_64/bin/objdump.exe `
  -DRECEIPT=D:/MyCode/SceneForge/app/build/new-portable-evidence/runtime-audit.json `
  -P app/tools/Audit-WindowsRuntime.cmake
```

`Record-Rfc008Evidence.py` 归档本轮固定日志、文档和产物摘要。记录前必须实际完成界面全量、独立包流程、核心全量及必要超时项复验，并核对包中全部文件；缺少、失败或不一致会拒绝生成通过回执。它不会将历史失败日志改为通过。

当前可运行包：`app/build/rfc008-portable-final/SceneForge.exe`。工程运行验证与公开发行许可审核分别记录，详见 `specs/008-rights-privacy-compliance/completion-scope.md`。
