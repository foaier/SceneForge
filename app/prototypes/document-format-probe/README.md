# 剧本文档格式原型样例

> 后续产品集成（2026-11-30）：以下为原型验证时的范围和记录。读取源码已移至 `app/src/documents/readers/` 并由原型测试与产品工作进程共用；应用已提供现有剧集的 DOCX/PDF 预览、人工校正及追加导入，详见 [应用说明](../../README.md) 和 [任务台账](../../../specs/002-story-and-script/tasks.md)。这不关闭其他格式、输出或完整兼容性验收。


此目录保存格式调研用的合成样例和可重复生成工具，不属于应用功能，也不证明生产级导入/导出已经实现。样例内容为原创虚构文本，不包含真实用户作品。

2026-11-30 新增 [PDFium 原生 C++ 验证](pdfium-validation.md)：固定版本的 DLL 已通过现用 MinGW/C++20 工具链链接；本地原型覆盖文本/扫描/混合页、中文及补充平面字符、损坏/加密、限额和源文件保护。应用目前已将有限 PDF 文本提取接入文档导入校正流程；本页较早的格式调研表记录的是原型阶段状态，不代表当前产品集成情况。

同日补齐 [DOCX 容器与结构读取验证](docx-validation.md)：libzip/zlib 按产品工具链重新构建，原型覆盖普通与异常容器、OPC 关系、正文/表格/修订分类和真实 Writer 往返文件。与 PDFium 一起启用后 CTest 4/4 通过；有限 DOCX/PDF 读取子范围已有可启动导入校正实现的证据，其他格式及输出验收继续独立跟踪。

2026-11-30 后续 Fountain 基础读取/输出已在独立原型通过原生往返和 fountain-js 对照，并接入产品；详见[Fountain 交换验证](../fountain-exchange-probe/README.md)。下表 Fountain 的旧条目记录本目录最初调研状态，不代表当前产品状态。FDX 基础交换现已接入，见 [FDX 验证](../fdx-exchange-probe/README.md)；真实编辑器 GUI 验收仍开放。

## 样例与验证边界

| 格式 | 样例 | 覆盖内容 | 已验证 | 尚未验证 |
|---|---|---|---|---|
| Fountain | `fixtures/fountain/representative.fountain` | 标题页字段、分集标题、场景标题、动作、角色、括号、对白、转场、注释、删稿区、UTF-8 中文 | 与 Fountain 官方语法页面逐项人工对照 | 未运行本产品解析器；Fountain 语法有意留白和上下文判定规则，不能据此宣称完整解析 |
| FDX | `fixtures/fdx/extended.fdx` | 标准段落类型、场景编号/长度/摘要、角色弧线提示、双人对白、页眉动态标签、水印容器 | XML 格式良好；节点依据公开 FDX 样例中可观察到的结构构造 | 未用 Final Draft/Fade In 打开和重新保存；公开格式说明不足，扩展节点和版本兼容仍需真实软件样例验证 |
| DOCX | `fixtures/docx/representative.docx` | OOXML 包、场景标题大纲级别、表格标题行、双栏节、页眉/页脚、分页、修订插入/删除、超链接、中英文字 | .NET 生成的原始包逐部件 ZIP/XML 检查通过；LibreOffice Writer 26.8.3.1 打开，转为 ODT 后再导出 DOCX；往返结果仍有 16 个段落、1 个表格、双栏节、分页、修订标记、超链接、页眉/页脚，标题、中文正文和对白可核对 | 仅验证本合成样例和 LibreOffice 版本；未验证 Microsoft Word、屏幕阅读器、复杂文本框/脚注/批注/嵌入对象/域和修订的接受/拒绝语义 |
| 含文本层 PDF | `fixtures/pdf/text-layer.pdf` | 标准 PDF 文本操作、常见段落字段、跨页面语义顺序不作保证 | pypdf 6.10.0 抽取 206 个字符；PdfPig 0.1.16 抽取 199 个字符并找到场景、对白锚点；LibreOffice 导出的两页 PDF 用 PdfPig 按页抽取 479 个字符并找到中英锚点；损坏截断文件返回可识别格式异常 | PdfPig 结果不含稳定段落间分隔，原始文本阅读顺序和剧本结构仍需校正；其 .NET/C# API 不等同于产品 C++ 依赖验证 |
| Qt 绘制文字 PDF | `fixtures/pdf/text-drawn.pdf` | 用 Qt Gui `QPdfWriter` 绘制可见文本 | pypdf 6.10.0 和 PdfPig 0.1.16 均抽取为 0 字符 | 证明视觉上的字不等于可提取文本；不作为文本层样例 |
| PDFium 原生提取 | 既有 PDF 样例、新增 `fixtures/pdf/libreoffice-writer.pdf` 与构建目录内的派生边界样例 | 独立 C++ 读取、逐页文本、Unicode、无文本提示、加密拒绝及失败分类 | PDFium 160.0.8179.0 + MinGW 13.1.0 + Qt 6.11.2 构建成功；原型 CTest 2/2 通过；合成文本 213 字符，Writer 两页为 334/179 字符，中英锚点保留 | 未做产品导入/校正界面、任务取消/超时、任意复杂 PDF 或辅助技术验收；详细许可、哈希及复现步骤见[验证记录](pdfium-validation.md) |
| DOCX 原生读取 | 新增 `fixtures/docx/libreoffice-roundtrip.docx`、既有 DOCX 与构建目录内派生样例 | 有界 ZIP、关系寻址、命名空间、段落/表格/修订和未知结构提示 | libzip 1.12.1 + zlib 1.4 + Qt Core 在 MinGW 13.1.0 构建通过；合成/Writer 文件各保留 16 个段落、4 个表格段落和修订分类；损坏、歧义、异常大小与 XML 边界被拒绝 | 未完成 Word 全版本、完整 OOXML schema、样式继承、导出与辅助技术验证；详见[DOCX 验证记录](docx-validation.md) |
| 扫描图片 PDF | `fixtures/pdf/scan-image-only.pdf` | 仅将页面图像绘制进 PDF，无文本绘制调用 | pypdf 6.10.0 和 PdfPig 0.1.16 均抽取为 0 字符；页面含一个图像对象 | 产品不承诺 OCR；未验证更多扫描格式及图像压缩方式 |
| LibreOffice PDF 输出与 PDF/UA | 临时目录中的 DOCX 导出 PDF | PDF 结构树、超链接说明和 PDF/UA-1 自动规则 | 默认导出含结构树，但 veraPDF PDF/UA-1 检查报 3 项失败；启用 `PDFUACompliance=true` 后，补充源 DOCX 超链接的 tooltip 再导出，veraPDF 1.30.4 报告 106 条规则通过、0 失败、1904 项检查通过 | 只验证一个合成 DOCX 转换样例和 PDF/UA-1 自动规则；不证明应用输出或屏幕阅读器体验合格，基础样例的未描述链接仍会失败 |

这些已存档样例只证明输入样本和生成路径可重复，不证明应用已经支持对应格式。2026-11-29 已对本合成 DOCX 执行 LibreOffice 打开/往返和输出验证；通过最终用户格式验收前，仍需真实 Final Draft/Fade In 与 Microsoft Word 文件或更多独立样本、产品解析器及失败路径验证。

## 重建样例

在 Windows PowerShell 中生成 DOCX：

```powershell
& .\app\prototypes\document-format-probe\GenerateDocxSample.ps1
```

使用 Qt 6 配置并生成三个 PDF 样例：

```powershell
cmake -S app/prototypes/document-format-probe -B app/build/document-format-probe -G Ninja -DCMAKE_PREFIX_PATH="E:\Qt\6.11.2\mingw_64"
cmake --build app/build/document-format-probe
$env:PATH = "E:\Qt\6.11.2\mingw_64\bin;$env:PATH"
$env:QT_QPA_PLATFORM = "offscreen"
& .\app\build\document-format-probe\SceneForgePdfSampleGenerator.exe .\app\prototypes\document-format-probe\fixtures\pdf
```

libzip 候选的可选读取 smoke target 需要先准备静态 libzip/zlib 安装前缀，然后打开原型 CMake 选项：

```powershell
cmake -S app/prototypes/document-format-probe -B app/build/document-format-probe-libzip -G Ninja -DCMAKE_PREFIX_PATH="E:\Qt\6.11.2\mingw_64" -DSCENEFORGE_BUILD_LIBZIP_SMOKE=ON -Dlibzip_DIR="<libzip 安装前缀>\lib\cmake\libzip" -DZLIB_LIBRARY="<zlib 安装前缀>\lib\libzs.a" -DZLIB_INCLUDE_DIR="<zlib 安装前缀>\include"
cmake --build app/build/document-format-probe-libzip --target SceneForgeLibzipSmoke
& .\app\build\document-format-probe-libzip\SceneForgeLibzipSmoke.exe .\app\prototypes\document-format-probe\fixtures\docx\representative.docx
```

## 许可和依赖边界

本原型没有把任何格式库加入产品。DOCX 样例由 Windows .NET `System.IO.Compression` 生成；PDF 文本层样例由原型写入最小 PDF 对象，视觉文字和扫描样例由 Qt Gui `QPdfWriter` 生成。2026-11-29 的 LibreOffice/veraPDF/PdfPig 临时验证记录见下文。pypdf 和 python-docx 仅作为本地样例检查工具，不是产品候选。`QPdfWriter` 的文字绘制样例不能被 pypdf 提取；最初三份 PDF fixture 均无结构标签；后续存档的 Writer PDF 含结构树，但不据此宣称可访问性合格。临时 LibreOffice 导出结果另按 PDF/UA-1 验证；该自动检查不证明屏幕阅读器可用。

候选项调查见 `docs/development/decisions.md`：libzip 1.12.1（BSD-3-Clause）与 zlib 1.4（zlib license）已在隔离原型中静态构建，并读取 DOCX 样例；MinGW 构建需要显式补充 `DWORD_MAX` 兼容定义，尚未加入产品依赖。Qt PDF 提供基于 PDFium 的文本提取 API，但开发机未安装该模块，且必须按具体 Qt 发行方案核对模块和第三方清单；`screenplay-tools` 为 MIT 的 C++ Fountain/FDX 解析器候选，但尚未以本产品语义模型做完整往返验证。上述库都未加入产品依赖。

2026-11-30 的优先 PDF 提取候选已更新为直接使用 PDFium C 接口，固定版本与许可材料见[原生验证记录](pdfium-validation.md)。这一原型成功构建运行，不依赖 Qt PDF 的模块安装；第三方包仅保存在构建目录。


## 2026-11-29 实际软件与提取器补充验证

使用官方 LibreOffice 26.8.3.1 Windows x64 MSI（官方公布 SHA-256：`0e6918c273eabbdbbd800ee0dacbbf130a14c13c2e4cec861b06dd59e015bf94`）在本机临时目录进行管理员镜像解压，不注册系统安装、不加入产品依赖。LibreOffice Writer 成功打开合成 DOCX，转为 ODT，再导出 DOCX；原始和往返包经 ZIP/XML 检查，结构计数相同：16 个段落、1 个表格、1 个双栏节、1 处显式分页、1 个插入修订、1 个删除修订、1 个超链接以及页眉/页脚。标题、中文动作、对白仍可检索。该结果只覆盖这份合成样例，不能代表 Word 兼容保证。

同一份样例可用 LibreOffice Writer 导出两页视觉 PDF。默认导出虽包含 `/StructTreeRoot`，veraPDF 1.30.4 以 PDF/UA-1 检查时，仍因缺 PDF/UA XMP 标识及链接替代描述而有 3 项规则失败。用 PDF 导出过滤器设置 `PDFUACompliance=true` 后，再给源 DOCX 超链接添加可读 tooltip，验证为 106 条规则通过、0 条失败、1904 项检查通过；保留未描述链接时仍有 2 项失败。这证明该样例的导出选项和替代文本会影响检查结果，不代表应用已经有 PDF/UA 导出，也不替代真实屏幕阅读器测试。veraPDF CLI 来自官方 1.30.4 安装归档，仅用于临时验证，不作为产品依赖。

PdfPig 0.1.16 是 Apache-2.0 的 .NET PDF 库，发布于 2026-08-22。本机用 .NET 10 测试台验证了合成文本层、LibreOffice 两页 PDF、无文本 Qt/扫描样例和截断输入：文字层样例找到场景/对白，但字符数为 199，与先前 pypdf 的 206 不同；两页输出按页可提取到 479 字符及中英锚点；截断文件抛出 `PdfDocumentFormatException`。PdfPig 页级文本没有保留足够段落分隔，须人工校正。它是有效的比较工具，但其 C# API 不适合作为本 C++20 产品的直接依赖，暂不选用。Qt PDF 仍是更贴近产品技术路线的候选；该 Qt 模块在当前 Qt 6.11.2 安装中缺失，模块许可/分发条件及本机实际 API 尚未验证。

上述 2026-11-29 的生成文件、安装包和测试台均位于系统临时目录，不属于产品源文件或依赖。2026-11-30 重新导出的 Writer PDF 已作为原创样例存档，并由独立 PDFium C++ 测试覆盖，见[验证记录](pdfium-validation.md)。DOCX 仍未经过 Microsoft Word/屏幕阅读器验证；PDF/UA 自动检查通过也不等同于辅助技术可用性结论。
