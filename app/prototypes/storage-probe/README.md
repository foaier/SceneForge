# 作品存储原型

此原型用于验证首阶段作品目录与 SQLite 的关键行为，不属于可交付应用功能。

## 验证范围

- 在本机 NTFS 目录中使用含中文的路径创建和重开 SQLite 作品数据库。
- 离线写入已提交后，通过 `VACUUM INTO` 生成一致快照，并恢复到新目录。
- 验证 SQLite WAL 模式、迁移失败回滚、成功迁移、两个连接争用写锁及释放后的重试。
- 以只读连接和 NTFS 拒绝写入 ACL 验证失败状态；另验证父目录缺失时 SQLite 不会自动创建无效作品，并通过应用仓库检查作品创建遇到拒绝写入时会明确失败。
- 用 `PRAGMA max_page_count` 限制数据库容量，触发 SQLite 的“database or disk is full”错误；验证失败不改变已提交内容。此方式不实际耗尽磁盘。
- 关闭连接后在同一卷移动作品目录，再次打开并读取已保存内容。

未验证网络共享、同步目录、可移动磁盘、跨卷移动、真实磁盘耗尽和多进程写入。它们不属于首阶段承诺支持的存储边界。

## 在 Windows 构建与运行

使用与 Qt 安装匹配的 C++ 工具链和 Ninja：

```powershell
cmake -S app/prototypes/storage-probe -B app/build/storage-probe -G Ninja -DCMAKE_PREFIX_PATH="<Qt 6 安装前缀>"
cmake --build app/build/storage-probe
```

运行主原型前，将 Qt 的 `bin`、匹配的编译器 `bin` 放入 `PATH`，并将 Qt 的 `plugins` 设为 `QT_PLUGIN_PATH`：

```powershell
$env:PATH = "<Qt 前缀>\bin;<编译器 bin>;$env:PATH"
$env:QT_PLUGIN_PATH = "<Qt 前缀>\plugins"
& .\app\build\storage-probe\SceneForgeStorageProbe.exe
```

当前开发机使用 Qt 6.11.2、MinGW 15.2.0、SQLite 3.53.4；NTFS 原型输出为全部核心检查通过。拒绝写入 ACL 补充检查可传入本机 Qt 和编译器位置：

```powershell
& .\app\prototypes\storage-probe\readonly-directory-probe.ps1 -QtRoot "<Qt 6 安装前缀>" -CompilerBin "<编译器 bin>"
```

该脚本只在系统临时目录创建随机测试目录，临时加入拒绝写入 ACL，检查后移除该目录。
