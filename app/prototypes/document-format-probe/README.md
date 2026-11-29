# 剧本文档格式原型样例

此目录保存格式调研用的合成样例和可重复生成工具，不属于应用功能，也不证明生产级导入/导出已经实现。样例内容为原创虚构文本，不包含真实用户作品。

## 样例与验证边界

| 格式 | 样例 | 覆盖内容 | 已验证 | 尚未验证 |
|---|---|---|---|---|
| Fountain | `fixtures/fountain/representative.fountain` | 标题页字段、分集标题、场景标题、动作、角色、括号、对白、转场、注释、删稿区、UTF-8 中文 | 与 Fountain 官方语法页面逐项人工对照 | 未运行本产品解析器；Fountain 语法有意留白和上下文判定规则，不能据此宣称完整解析 |
| FDX | `fixtures/fdx/extended.fdx` | 标准段落类型、场景编号/长度/摘要、角色弧线提示、双人对白、页眉动态标签、水印容器 | XML 格式良好；节点依据公开 FDX 样例中可观察到的结构构造 | 未用 Final Draft/Fade In 打开和重新保存；公开格式说明不足，扩展节点和版本兼容仍需真实软件样例验证 |
| DOCX | `fixtures/docx/representative.docx` | OOXML 包、场景标题大纲级别、表格标题行、双栏节、页眉/页脚、分页、修订插入/删除、超链接、中英文字 | 由 .NET 压缩包 API 生成；逐部件验证 ZIP 包和 XML 可解析 | 未用 Word/LibreOffice 或屏幕阅读器验证；文本框、脚注、批注、嵌入对象、域、复杂表格和修订接受/拒绝语义未验证 |
| 含文本层 PDF | `fixtures/pdf/text-layer.pdf` | 标准 PDF 文本操作、常见段落字段、跨页面语义顺序不作保证 | 合成单页 PDF；pypdf 6.10.0 抽取 206 个字符，内容和预期一致 | 仅验证合成 ASCII 样例；无结构标签，未验证阅读顺序异常、中文字体、真实办公软件文件或产品候选提取器 |
| Qt 绘制文字 PDF | `fixtures/pdf/text-drawn.pdf` | 用 Qt Gui `QPdfWriter` 绘制可见文本 | pypdf 6.10.0 抽取 0 个字符 | 证明视觉上的字不等于已验证的 PDF 文本层；不作为文本导入样例 |
| 扫描图片 PDF | `fixtures/pdf/scan-image-only.pdf` | 仅将页面图像绘制进 PDF，无文本绘制调用 | pypdf 6.10.0 抽取 0 个字符；PDF 页面含一个图像对象 | 产品不承诺 OCR；未验证更多扫描格式及图像压缩方式 |

这些样例只证明输入样本和生成路径可重复，不证明应用已经支持对应格式。通过最终用户格式验收前，还需要至少用真实 Final Draft、Microsoft Word 或 LibreOffice 导出的样本进行互操作测试，并对确有文本层的 PDF 使用选定的提取器做文本抽取、顺序及失败路径测试。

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

本原型没有把任何格式库加入产品。DOCX 样例由 Windows .NET `System.IO.Compression` 生成；PDF 文本层样例由原型写入最小 PDF 对象，视觉文字和扫描样例由 Qt Gui `QPdfWriter` 生成。pypdf 和 python-docx 仅作为本地样例检查工具，不是产品候选。`QPdfWriter` 的文字绘制样例不能被 pypdf 提取；所有 PDF 样例均无结构标签，尚无证据证明生成可访问 PDF。

候选项调查见 `docs/development/decisions.md`：libzip 1.12.1（BSD-3-Clause）与 zlib 1.4（zlib license）已在隔离原型中静态构建，并读取 DOCX 样例；MinGW 构建需要显式补充 `DWORD_MAX` 兼容定义，尚未加入产品依赖。Qt PDF 提供基于 PDFium 的文本提取 API，但开发机未安装该模块，且必须按具体 Qt 发行方案核对模块和第三方清单；`screenplay-tools` 为 MIT 的 C++ Fountain/FDX 解析器候选，但尚未以本产品语义模型做完整往返验证。上述库都未加入产品依赖。

