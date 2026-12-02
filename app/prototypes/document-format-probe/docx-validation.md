# DOCX 容器与结构读取验证

> 后续产品集成（2026-11-30）：以下为原型验证时的范围和记录。读取源码已移至 `app/src/documents/readers/` 并由原型测试与产品工作进程共用；应用已提供现有剧集的 DOCX/PDF 预览、人工校正及追加导入，详见 [应用说明](../../README.md) 和 [任务台账](../../../specs/002-story-and-script/tasks.md)。这不关闭其他格式、输出或完整兼容性验收。


验证日期：2026-11-30。归属：TASK-R002-016 / DEC-003。结论：固定 libzip + zlib 与 Qt XML 读取路线通过现用工具链构建、原创 DOCX、真实 Writer 往返文件和边界输入验证，可启动有限范围的 DOCX 导入校正实现。此原型不写作品数据库，不交付产品导入功能，不证明 Microsoft Word 全版本兼容或导出可访问性。

## 固定依赖与职责

| 项目 | 验证结果 |
|---|---|
| libzip | 1.12.1，BSD-3-Clause；从之前固定的源码目录重新用 MinGW GCC 13.1.0 构建静态库 |
| zlib | 1.4，zlib license；同一编译器静态构建 |
| 工具链 | ISO C++20、Qt 6.11.2、MinGW GCC/G++ 13.1.0，和现有产品构建一致 |
| 构建适配 | libzip 继续需要 `DWORD_MAX=4294967295UL` 定义；禁用额外压缩库、外部加密后端及上游工具/示例/测试构建；原型只接收 Store 和 Deflate 成员 |
| 发行边界 | 正式静态链接时保留 libzip 版权与 BSD 三条款、zlib 版权/许可及适用 Qt 发行声明；当前库位于被忽略的构建目录，尚未加入产品 |
| 容器读取 | `bounded_zip_reader` 用只读内存源打开 ZIP，检查目录、限额、CRC 和成员读取结果，不解压到磁盘 |
| 结构检查 | `docx_inspector` 使用 Qt Core 的 `QXmlStreamReader` 校验 XML、OPC 关系及主文档，返回段落、原始样式 ID、表格归属、修订文本分类和需校正事项 |
| 命令行 | `SceneForgeDocxProbe` 仅输出结构计数、错误类别和校正事项，不把作品正文打印到终端 |

完整文档任务仍有 Fountain/FDX、打印稿、导出及互操作验收项。此次仅完成可实施 DOCX 读取子范围的原型证据，不以读取库通过代替导入预览、人工确认、原件持久保留和失败/取消流程。

## 输入与结果

| 场景 | 观察与检查 |
|---|---|
| `representative.docx` | 8 个部件、16 个正文段落，其中 4 个表格内段落；中英正文、场景样式 ID、对白、外部链接显示文字均可检索；插入/删除修订分别保留 |
| `libreoffice-roundtrip.docx` | 从既有 26.8.3.1 Writer 的 DOCX→ODT→DOCX 结果存档；12 个部件、16 个段落、4 个表格段落，中英正文和修订仍可读取；新增的编号、边框、方向等构造列为待校正 |
| Store / Deflate、命名空间前缀变化 | 提取的段落顺序与文字相同；不依赖固定 `w:` 前缀 |
| 主文档改名为 `word/story.xml` 或 `word/story.data` | 同步修改 OPC 根关系、关系文件及内容类型后可读，证明没有写死正文路径或依赖 `.xml` 后缀；非 XML 后缀主部件同样拒绝 DTD 和过深嵌套 |
| 外部链接、页眉页脚、表格、双栏、修订 | 均列出校正事项；外部链接不会被请求或下载；页眉页脚未混入正文；插入/删除文本不被自动接受或拒绝；表格仅保留归属，不宣称还原版式 |
| 未知 Word / 扩展元素 | 按元素名称列出未处理构造；原件继续保留，不声称未知内容已经转换 |
| 普通 ZIP、主文档缺失、关系越界/多义、重复关系 ID、外部主文档 | 拒绝并给出可区分错误类别；不返回部分段落 |
| 宏文档主类型、错误根元素、无正文 body | 拒绝；不把 `.docm` 或仅改扩展名的容器当作已支持 DOCX |
| 重复成员、仅大小写不同的同名部件 | 拒绝；libzip 的严格检查可能先于原型名称检查报错 |
| 越界路径、绝对成员名、反斜杠成员名、百分号编码成员名、符号链接 | 拒绝；本原型仅支持普通 OPC 部件路径，不宣称所有合法 URI 编码均兼容 |
| CRC 损坏、截断容器、加密标志 | 拒绝且原件摘要不变；加密样例仅验证声明加密时不接受，不代表真实 Office 加密容器或完整加密算法互操作已验证 |
| BZip2 成员、异常膨胀比、数量/大小限额 | 明确拒绝，不尝试使用未启用的压缩算法，不返回已读的部分结果 |
| XML 不完整、DTD、过深嵌套 | 拒绝，分别记录解析失败、DTD 不在范围或超过 XML 限额；不解析外部实体 |
| 中文/空格路径、失败后重读 | 结果一致，源文件 SHA-256 不变；过程没有生成成员解压文件 |

所有边界样例由 `generate_docx_boundary_samples.py` 使用 Python 标准库从原创 DOCX 派生，输出到构建目录。它们不是来自真实用户的恶意文件或模糊测试语料。初次测试发现 Windows 的 `ZipInfo` 会自动规范化反斜杠，生成器已修正以确保该用例确实测试原始反斜杠名称。

原型默认限额：归档 32 MiB、单成员 8 MiB、总展开 64 MiB、2048 个成员、膨胀比 200；每个 XML 部件最多 256 层和 50 万 token。元数据检查之后仍按实际读取字节限制大小，并读取到成员结束以核对 CRC。这些是原型范围，不是对解析器内部所有资源的保证，也未冻结为产品限制。

当前仅保留直接样式 ID，不计算样式继承，不自动认定影视剧本角色/对白类型；严格 OOXML 命名空间可被识别，但未完成所有 Strict 方言测试。字段指令只保留并提示，不执行；图片、嵌入对象、批注、脚注、页眉页脚及其他部件仍在原件中，不代表已转换为产品对象。完整 OOXML schema 验证、Word 独立样本、字体/分页、输出往返和辅助技术体验仍未完成。

`fixtures/docx/libreoffice-roundtrip.docx` 是本项目原创样例经 LibreOffice 26.8.3.1 往返生成的文件，SHA-256：`ccff9fe8878a48593f1f2475263033ab2a4d89d06da34fd1976d8e72ceabfa16`。原始输入为相邻的 `representative.docx`；重建可分别用独立 Writer 配置目录执行 `--headless --convert-to odt`，再对 ODT 执行 `--convert-to 'docx:Office Open XML Text'`。重新保存的时间戳和布局元数据可能改变字节摘要，应以内容锚点和结构核对作为复验依据。

## 重复验证

使用既有固定源码 `app/build/libzip-review/zlib-1.4` 与 `libzip-1.12.1`。全新环境从 [zlib v1.4](https://github.com/madler/zlib/releases/tag/v1.4) 和 [libzip v1.12.1](https://github.com/nih-at/libzip/releases/tag/v1.12.1) 获取对应版本，并保留各自的许可证。以下路径基于本机环境，构建产物均放在 `app/build/`：

```powershell
cmake -S app/build/libzip-review/zlib-1.4 -B app/build/docx-probe-deps/zlib-build -G Ninja -DCMAKE_C_COMPILER=E:/Qt/Tools/mingw1310_64/bin/gcc.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe -DCMAKE_INSTALL_PREFIX=D:/MyCode/SceneForge/app/build/docx-probe-deps/install -DCMAKE_BUILD_TYPE=Release -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_STATIC=ON -DZLIB_BUILD_TESTING=OFF
cmake --build app/build/docx-probe-deps/zlib-build --parallel 4
cmake --install app/build/docx-probe-deps/zlib-build
cmake -S app/build/libzip-review/libzip-1.12.1 -B app/build/docx-probe-deps/libzip-build -G Ninja -DCMAKE_C_COMPILER=E:/Qt/Tools/mingw1310_64/bin/gcc.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe -DCMAKE_INSTALL_PREFIX=D:/MyCode/SceneForge/app/build/docx-probe-deps/install -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF -DBUILD_OSSFUZZ=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF -DENABLE_COMMONCRYPTO=OFF -DENABLE_GNUTLS=OFF -DENABLE_OPENSSL=OFF -DENABLE_WINDOWS_CRYPTO=OFF -DENABLE_BZIP2=OFF -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF -DZLIB_LIBRARY=D:/MyCode/SceneForge/app/build/docx-probe-deps/install/lib/libzs.a -DZLIB_INCLUDE_DIR=D:/MyCode/SceneForge/app/build/docx-probe-deps/install/include '-DCMAKE_C_FLAGS=-DDWORD_MAX=4294967295UL'
cmake --build app/build/docx-probe-deps/libzip-build --parallel 4
cmake --install app/build/docx-probe-deps/libzip-build
```

将 Python 路径替换为可用的 Python 3 解释器。单独启用 DOCX 原型：

```powershell
cmake -S app/prototypes/document-format-probe -B app/build/document-format-probe-docx -G Ninja -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64 -DSCENEFORGE_BUILD_DOCX_PROBE=ON -Dlibzip_DIR=D:/MyCode/SceneForge/app/build/docx-probe-deps/install/lib/cmake/libzip -DZLIB_LIBRARY=D:/MyCode/SceneForge/app/build/docx-probe-deps/install/lib/libzs.a -DZLIB_INCLUDE_DIR=D:/MyCode/SceneForge/app/build/docx-probe-deps/install/include -DPython3_EXECUTABLE="<Python 路径>"
cmake --build app/build/document-format-probe-docx
ctest --test-dir app/build/document-format-probe-docx --output-on-failure
$env:PATH = "E:\Qt\6.11.2\mingw_64\bin;$env:PATH"
& .\app\build\document-format-probe-docx\SceneForgeDocxProbe.exe .\app\prototypes\document-format-probe\fixtures\docx\libreoffice-roundtrip.docx
```

收尾复查补充非 `.xml` 主部件样例，复现了按后缀预检 XML 时漏检 DTD/深度的问题；已改为对关系定位得到的主部件同样执行验证。新增回归由失败变为通过，DOCX 两项 CTest 重跑 2/2 通过（0.85 秒）。

本轮同时打开 PDFium 原型（另加 `SCENEFORGE_BUILD_PDFIUM_PROBE=ON` 和已验证的 `PDFium_DIR`，Python 环境需有前述 PDF 边界测试依赖），统一构建后的 **CTest 4/4 通过**：DOCX 样例生成、DOCX C++ 验证、PDF 样例生成及 PDF C++ 验证。产品构建未增加第三方依赖，也未重复运行产品原有五项 CTest。

## 公开 Word 元数据样例补充（2026-11-30）

新增 [word-public.docx](fixtures/docx/word-public.docx)，来自 python-openxml/python-docx 的固定提交 `e45454602b53e8e572b179ccf1c91093ec9f4ed7`，原路径 `tests/test_files/test.docx`。[来源与摘要](fixtures/docx/word-public.json)、[MIT 许可](fixtures/docx/python-docx-LICENSE)随样例保存。文件 31773 字节，SHA-256 `fba1c76b66ff30982e5281941ca1111eaeaeb092abb6dfbe1730bed3774f40b6`。

样例 app.xml 的 Application 为 Microsoft Macintosh Word，AppVersion 14.0000；正文为两个普通段落。独立 OOXML 读取记录的原文为 `python-docx was here!` 和 `python-docx was here too!`，产品导入测试按这两段核对并检查原件摘要不变。这是带 Word 元数据的社区测试文档，不是本机 Word GUI 往返，也不验证复杂剧本布局或新版 Word 行为。
