# 文档读取依赖

| 组件 | 固定版本 | 许可材料 |
|---|---|---|
| libzip | 1.12.1，MinGW 13.1.0 静态构建 | `libzip-LICENSE`，BSD-3-Clause |
| zlib | 1.4，MinGW 13.1.0 静态构建 | `zlib-LICENSE`，zlib license |
| PDFium 社区构建 | bblanchon/pdfium-binaries chromium/8179，160.0.8179.0，Windows x64，无 V8/XFA | `pdfium/packaging-LICENSE` 和 `pdfium/` 全部 18 个上游许可文件 |

PDFium 的社区打包工程使用 MIT，但该 DLL 所含组件并非全部使用 MIT。不得只保留打包许可、删除其余适用版权与许可材料。此目录由产品构建复制到工作进程旁的 `licenses/documents/`，发布时须一起保留。Qt 本身的发行声明另外按实际 Qt 发行方案处理。

PDFium DLL SHA-256：`b9324fe77556753e24443b8ff1d03b39a3aa01ccd6e56e7debb82922438e8965`。

来源、归档哈希和原型证据见 [PDFium 验证](../../prototypes/document-format-probe/pdfium-validation.md) 与 [DOCX 验证](../../prototypes/document-format-probe/docx-validation.md)。

上游许可文件按发行归档原字节保留，部分文件采用历史文本编码。`pdfium/libjpeg_turbo.md` 中的 `README.ijg` 指向同批上游 IJG 声明，本目录对应文件为 [libjpeg_turbo.ijg](pdfium/libjpeg_turbo.ijg)。不改写上游许可正文。
