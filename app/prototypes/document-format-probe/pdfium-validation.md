# PDFium 原生文本提取验证

> 后续产品集成（2026-11-30）：以下为原型验证时的范围和记录。读取源码已移至 `app/src/documents/readers/` 并由原型测试与产品工作进程共用；应用已提供现有剧集的 DOCX/PDF 预览、人工校正及追加导入，详见 [应用说明](../../README.md) 和 [任务台账](../../../specs/002-story-and-script/tasks.md)。这不关闭其他格式、输出或完整兼容性验收。


验证日期：2026-11-30。归属：TASK-R002-016 / DEC-003。结论：PDFium 的原生 C 接口已通过本机 C++20 构建、样例读取与失败路径验证，可作为 PDF 文本提取的优先候选。此目录仍是独立原型，应用尚未集成 PDF 导入；格式任务的完整验收门不在此关闭。

## 依赖与构建证据

| 项目 | 固定值 / 结果 |
|---|---|
| 二进制来源 | [bblanchon/pdfium-binaries chromium/8179](https://github.com/bblanchon/pdfium-binaries/releases/tag/chromium/8179)，发布于 2026-11-23；社区构建包，并非 Qt 或 Google 的安装包 |
| 包版本 | `160.0.8179.0`，`pdfium-win-x64.tgz`，Windows x64，无 V8、无 XFA |
| 归档 SHA-256 | `836a77c9053f624839c66010cddea7b675628a36b8831d2330178bb169d241b6`，与 GitHub Release asset 的 digest 一致 |
| DLL SHA-256 | `b9324fe77556753e24443b8ff1d03b39a3aa01ccd6e56e7debb82922438e8965` |
| 工具链 | 项目现用 MinGW GCC 13.1.0、Qt 6.11.2、ISO C++20；成功链接包内 `pdfium.dll.lib`，运行时加载 `pdfium.dll` |
| API | `FPDF_LoadMemDocument64`、逐页读取、`FPDFText_CountChars`、`FPDFText_GetUnicode`；没有依赖 .NET、Python PDF 提取 API 或 Qt PDF 模块 |
| 测试 | 独立原型 CTest 2/2 通过：边界样例生成与 C++ 集成测试；产品原有五项 CTest 未因本次原型增加或改变 |

归档根 `LICENSE` 为社区打包工程的 MIT 文本，不能据此把所有内容都标为 MIT。`licenses/pdfium.txt` 含 PDFium 的 BSD 风格条款及 Apache-2.0 文本；`licenses/` 另含 Abseil、AGG、Dragonbox、fast_float、FreeType、HarfBuzz、Highway、ICU、LCMS、libjpeg-turbo、OpenJPEG、libpng、LLVM libc、simdutf 和 zlib 的文本（共 18 个文件）。分发这一固定构建时需保留完整根 LICENSE 和整个 licenses 目录及适用声明，不能只附 PDFium 的单独许可。原型没有把 DLL 或第三方头文件加入仓库。若改用其他版本、构建参数或自行构建，需重新核对所含组件和许可；本记录不覆盖依赖升级。

## 实测范围

| 输入 / 条件 | 实测结果 | 保留的边界 |
|---|---|---|
| 既有 `text-layer.pdf` | 1 页，213 个 Unicode 标量；场景、动作、对白和第二栏文本可检索 | 计数包含生成的空白和换行，与 pypdf / PdfPig 不同；不据字符数判断哪个结果语义更准确 |
| `libreoffice-writer.pdf` | 2 页，分别为 334 / 179 个 Unicode 标量；找到中文“玛雅找到最后一卷胶片。”、英文对白及第二页场景 | 页眉/页脚混入提取顺序，长场景标题折行，修订显示内容不自动变为已接受修订；必须人工校正 |
| `text-drawn.pdf` 与 `scan-image-only.pdf` | 各 1 页、0 字符，状态 `no_text` | 只能说明没有可用文本，不能单凭结果断言是扫描件；不执行 OCR |
| 文本页 + 图像页 | 两页都保留，第二页为空，状态 `mixed_text` | 不静默跳过无文本页面，不报告整份作品已识别 |
| 中文与 U+20000 | 保留“镜造𠀀”，3 个 Unicode 标量、4 个 UTF-16 单元 | 原型修复了将有效 UTF-16 代理对当作无效字符的丢字问题 |
| 显式不可映射字符 | 输出替代字符并记录数量，状态 `partial_text` | 不能恢复未知字形原意；不把替代结果视为完整文本 |
| 中文及带空格路径 | 与原路径提取结果相同 | 先通过 Qt 读取字节，避免把 Windows 路径误当成本地窄字符编码 |
| AES-256 密码保护；空打开密码但仍加密 | 均返回 `encrypted`，不输出页面结果 | 本原型不处理解密，也不新增产品的密码输入需求 |
| 截断到 40 字节、非 PDF、空文件、无页面 PDF | 均返回 `invalid_document` | PDFium 可能修复某些其他损坏文件；此测试不承诺所有截断均被拒绝 |
| 文件不存在 | 返回 `io` | 源文件保持不变 |
| 文件 / 页数 / 单页和总文本限额 | 分别返回 `file_limit` / `page_limit` / `text_limit`；总长度在后续页超过限额时，不返回前面已读页作为成功结果 | 原型默认 32 MiB、256 页、单页 100 万个提取项、总计 400 万；不是产品限制或解析器内部内存/时间保证 |
| 失败后重读、报告目标与源 PDF 相同 | 重读成功且原件摘要不变；相同路径输出明确拒绝 | 不覆盖源文件，不写作品数据库 |

测试中的加密、混合页、乱码和截断输入均由本仓库原创样例派生，不包含真实用户作品。辅助生成器使用 `pypdf 6.10.0` 和 `cryptography 49.0.0`，只生成测试输入，不参与 C++ 提取。

原型串行初始化和关闭 PDFium，使用 RAII 释放文档、页面及文本句柄。默认终端报告只列状态、错误类别和页级计数；指定报告路径后才保存提取文本。正式接入仍需落实独立任务的取消/超时、错误回传与原件持久保留，不能直接把原型同步函数放到界面线程。没有进行解析器模糊测试、全部字体编码、隐藏/裁剪文本过滤、任意复杂阅读顺序或屏幕阅读器验收；文本可提取不等于 PDF/UA 合格。

## 重复验证

在仓库根目录运行，先把固定依赖放入被忽略的构建目录，不修改系统安装：

```powershell
$probeDeps = Join-Path (Get-Location) 'app/build/pdfium-probe-deps'
New-Item -ItemType Directory -Force -Path $probeDeps | Out-Null
$archive = Join-Path $probeDeps 'pdfium-win-x64-8179.tgz'
Invoke-WebRequest 'https://github.com/bblanchon/pdfium-binaries/releases/download/chromium/8179/pdfium-win-x64.tgz' -OutFile $archive
if ((Get-FileHash $archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne '836a77c9053f624839c66010cddea7b675628a36b8831d2330178bb169d241b6') { throw '归档哈希不匹配' }
tar -xzf $archive -C $probeDeps
if ($LASTEXITCODE -ne 0) { throw '解压失败' }
```

将下列 Python 路径替换为已安装上述测试依赖的解释器；`PDFium_DIR` 指向刚解压的目录。原型 CMake 默认关闭 PDFium，仅显式打开选项时查找依赖。

```powershell
cmake -S app/prototypes/document-format-probe -B app/build/document-format-probe-pdfium -G Ninja -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64 -DSCENEFORGE_BUILD_PDFIUM_PROBE=ON -DPDFium_DIR="$probeDeps" -DPython3_EXECUTABLE="<Python 路径>"
cmake --build app/build/document-format-probe-pdfium
ctest --test-dir app/build/document-format-probe-pdfium --output-on-failure
$env:PATH = "E:\Qt\6.11.2\mingw_64\bin;$env:PATH"
& .\app\build\document-format-probe-pdfium\SceneForgePdfiumTextProbe.exe .\app\prototypes\document-format-probe\fixtures\pdf\libreoffice-writer.pdf
```

新增的 `fixtures/pdf/libreoffice-writer.pdf` 由现有 `fixtures/docx/representative.docx` 经 LibreOffice Writer **26.8.3.1**（构建 `861effc5289d539f15c4c18d1ba8579ffd78728b`）实际导出。已存档文件的 SHA-256 为 `bb2a143dd40edc42adc197f1477ee34d7edb18a169cb30f0cf395a2c49bd936d`。使用独立配置目录重复转换：

```powershell
& '<LibreOffice program 目录>\soffice.com' '-env:UserInstallation=file:///D:/MyCode/SceneForge/app/build/document-format-probe-pdfium/office-profile' --headless --convert-to 'pdf:writer_pdf_Export' --outdir 'D:\MyCode\SceneForge\app\build\document-format-probe-pdfium\office-output' 'D:\MyCode\SceneForge\app\prototypes\document-format-probe\fixtures\docx\representative.docx'
```

重导出时元数据、字体和时间戳可能使字节摘要不同，须核对页数与内容锚点后再更新存档样例；不要求每次生成相同的二进制。
