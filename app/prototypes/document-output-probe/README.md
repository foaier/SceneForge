# 剧本 DOCX / PDF 输出验证

对应 TASK-R002-016 的输出子范围及 TASK-R002-014。原型直接编译产品的 `exportdocument` 和两个 `writers`，用已有 DOCX/PDF 读取器核对结果，不维护另一份输出实现。

## 已选路线与证据

2026-11-30，Windows x64、MinGW 13.1.0、C++20、Qt 6.11.2：

- DOCX 使用 Qt XML 写出普通 OOXML 正文、语义段落样式、A4 页面、对白缩进及页脚页码；容器复用 libzip 1.12.1 + zlib 1.4，不引入新依赖。
- PDF 使用 Qt Gui 的 QPdfWriter 和 QTextLayout，逐行分页、按当前页绘制。Windows 无窗口进程加载系统已有的微软雅黑常规与粗体；缺少所需字体/字符时明确失败，可改用 DOCX。字体不复制进产品发行包。
- 独立原型 CTest 1/1 通过（0.51 秒）。每个模板使用 209 个段落、200 个唯一正文标记，以及中英文字、XML 特殊字符、换行和末页锚点。DOCX 自读正文与语义样式一致；PDF 标记各一次且顺序一致；已有文件拒绝覆盖。

| 模板 | 原生 PDF 页数 | DOCX 段落 | Writer 往返正文 | Writer 生成 PDF |
|---|---:|---:|---|---|
| short_drama | 8 | 209 | 209 段逐段相同 | 10 页，200 个标记各一次且有序 |
| screenplay | 13 | 209 | 209 段逐段相同 | 10 页，200 个标记各一次且有序 |
| plain | 7 | 209 | 209 段逐段相同 | 10 页，200 个标记各一次且有序 |

真实 LibreOffice 26.8.3.1 验证链为 DOCX → ODT → DOCX → PDF，三个模板均保留中文、特殊字符及末页文字。Writer 会调整样式 ID、分页表达和字体排版，不承诺与原生 PDF 页数一致。原生 PDF 第一页已渲染检查；此证据不代表每页视觉验收或 Microsoft Word 兼容认证。

本次本机产物位于 `app/build/document-output-probe/samples/run-qnSrYn/`，往返文件与 `verification.json` 位于 `app/build/document-output-probe/crosscheck-qnSrYn/`。构建目录不入库，可按下面命令重新生成。

## 复现

在仓库根目录运行，替换工具链和固定依赖路径。依赖来源、哈希、重建步骤与许可沿用 [DOCX 读取验证](../document-format-probe/docx-validation.md)和 [PDFium 验证](../document-format-probe/pdfium-validation.md)。PDFium 仅供此原型读回 PDF，产品输出进程不链接它。

```powershell
cmake -S app/prototypes/document-output-probe -B app/build/document-output-probe -G Ninja -DCMAKE_CXX_COMPILER="<MinGW>/bin/g++.exe" -DCMAKE_MAKE_PROGRAM="<Ninja>/ninja.exe" -DCMAKE_PREFIX_PATH="<Qt前缀>" -Dlibzip_DIR="<依赖目录>/lib/cmake/libzip" -DZLIB_LIBRARY="<依赖目录>/lib/libzs.a" -DZLIB_INCLUDE_DIR="<依赖目录>/include" -DPDFium_DIR="<固定PDFium包目录>"
cmake --build app/build/document-output-probe --parallel 4
ctest --test-dir app/build/document-output-probe --output-on-failure
```

成功日志列出本轮 `samples/run-XXXXXX` 目录。LibreOffice 只作验证工具，不是产品依赖。以下使用独立配置和新的输出目录，保留原始 DOCX：

```powershell
$probeSamples = (Resolve-Path "app/build/document-output-probe/samples/<本轮目录>").Path
$probeOffice = "<LibreOffice>/program/soffice.com"
$probeCrosscheck = (New-Item -ItemType Directory "app/build/document-output-probe/<新的往返目录>").FullName
$probeProfile = ([Uri]::new((Join-Path $probeCrosscheck "office-profile"))).AbsoluteUri
foreach ($probeTemplate in @("short_drama", "screenplay", "plain")) {
    & $probeOffice "-env:UserInstallation=$probeProfile" --headless --convert-to odt --outdir "$probeCrosscheck/odt" "$probeSamples/$probeTemplate.docx"
    & $probeOffice "-env:UserInstallation=$probeProfile" --headless --convert-to docx --outdir "$probeCrosscheck/docx" "$probeCrosscheck/odt/$probeTemplate.odt"
    & $probeOffice "-env:UserInstallation=$probeProfile" --headless --convert-to pdf --outdir "$probeCrosscheck/pdf" "$probeCrosscheck/docx/$probeTemplate.docx"
}
python app/prototypes/document-output-probe/verify_roundtrip.py $probeSamples $probeCrosscheck
```

最后一步需要验证环境已有 `pypdf`；脚本只读文件并打印结果。它把真实换行和分页符分开核对，不将 Writer 改写的分页符误判成正文变化。

## 修正记录与支持边界

- 曾用整篇文档裁剪绘制多页 PDF，导致不可见正文重复进入其他页文本层；已改为只绘制各页的实际行。粗体采用系统真实粗体，避免合成粗体引入重复文本。200 个唯一标记验证专门覆盖这些问题。
- 支持三种固定用途模板及普通文本段落，尚无自定义模板、复杂表格、图片、嵌套修订、双人对白排版或完整 Office schema 验证。通用结构稿是 PDF/DOCX 交付样式，不是 Fountain/FDX 交换实现。
- PDF 仅作为阅读/打印稿；文本提取通过不等于 PDF/UA、标签阅读顺序或屏幕阅读器验收。之前 LibreOffice 合成样例的 veraPDF 结果不转移到本原生输出器。
- 模型上限 10000 段/400 万字符，DOCX 单部件 8 MiB，PDF 256 页；产品进程另有 60 秒超时及最终文件 64 MiB 限额。它们不是任意输入的性能保证。
- Microsoft Word、更多真实剧本、其他操作系统、字体嵌入权利的具体发行场景及辅助技术仍需分别验证。TASK-R002-016 整体保持部分完成。
