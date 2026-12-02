# FDX 基础交换原型

## 收尾补充（2026-11-30）

已接入产品读取/输出工作进程、人工校正、导入草稿恢复、原件归档及资料包。以下同时保留原型证据与当前产品边界。FDX 原件仍保留全部扩展，编辑稿只采用用户确认的内容；导出预览逐段列出降级。

增加 [Final Draft v5 样例](../document-format-probe/fixtures/fdx/final-draft-v5.fdx)，来源为已下载的 `wildwinter/screenplay-tools` 仓库 `tests/TestFDX-FD.fdx`，对应调查固定提交 `d0bd5587d5bbe395b12ccda2bb277ce93cf4e0a6`，MIT [许可](../document-format-probe/fixtures/fdx/screenplay-tools-LICENSE)一并保留。SHA-256 为 `002f95c4ba79c95c61ed23fd1a92d14c2c01d9e34fdc69f7eccc050bd06109fa`。样例名称/来源支持社区 Final Draft 导出样例的判断，未亲自验证其生成过程。

版本 5 的 16 段正文经 XML 独立核对全部保留，49 项扩展/设置默认排除并可查看损失。自有写出 → 独立 Python screenplay-tools 解析/写出 → 自有读回，16 段文字/类型一致。原型 CTest 1/1 通过（0.37 秒）。[验证脚本](verify_independent.py)接受原型程序、样例、已有独立库的 `python/src` 和输出目录四个参数；本轮证据位于 `app/build/fdx-exchange-probe/samples/interop-pjsubq7_/evidence.json`。该库仅用于对照，不进入产品依赖；其复杂 FDX 解析缺陷依然存在，不能用于转换用户原始扩展文档。

本次依据足以支持六类基础段落及所列损失的有限产品接入，详见 DEC-003 更新；真实编辑器 GUI、完整扩展语义和辅助技术仍未验收。

对应 TASK-R002-016/018。2026-11-30，使用现有 C++20、MinGW 13.1.0 和 Qt 6.11.2 实现有界 XML 读取及输出。代码位于 `app/src/documents/readers/fdxreader.*` 和 `writers/fdxwriter.*`，原型与产品工作进程共用实现，已接入界面、原件归档与导入草稿恢复。

## 已有证据

- 独立 CTest 1/1 通过（0.28 秒）。原创[扩展样例](../document-format-probe/fixtures/fdx/extended.fdx)读出 12 个基础正文项和 5 个默认排除项；双人对白完整保留，标题页、摘要、场景扩展、页眉和水印不自动混入正文，原文件不变。
- 输出原创样例包含 10 个基础语义段落，覆盖中英文、跨行文字、XML 特殊字符及 4 个正文锚点。原生读回后类型和文字一致。
- 用 [Python 标准库 XML 核对脚本](verify_xml.py)独立读取同一输出，10 段类型/文字一致、4 个锚点各出现一次，标题页存在。该脚本没有第三方依赖，不参与产品运行；XML 对照不等同独立编剧软件往返验证。
- 边界覆盖 ScriptNote、未知类型和结构、样式属性提示、多 Text 节点、U+2028、裸文字与混合内容的默认排除、DTD/实体、畸形 XML、重复正文容器、命名空间、未知版本、深度/段落限额、原件不变与已有输出保护。失败不返回部分成功。

## 转换范围

| 内容 | 原型行为及已知损失 |
|---|---|
| 场景、动作、角色、对白、括号、转场 | 根节点声明版本为 1/2/3/5 时尝试读取六类基础段落；不承诺这些版本的完整兼容。输出使用 Version 3 |
| 多个 Text 节点 | 按文件顺序拼接，保留文字；样式和修订属性列为损失，未自动恢复格式或修订关系 |
| 双人对白 | 读取时按文件顺序展开，保留全部子段落；同步关系仅留在原件，输出不能重建双栏对白 |
| 标题页、ScriptNote、场景摘要/属性、页眉、水印及未知节点 | 保留可读文字及位置，默认排除，列出扩展节点/属性供核对；完整结构只在原件，不自动写回 |
| 场号 | 读取 Number 属性时显示原场号及损失说明，不建立独立编号字段；当前写入器没有 Number 属性输出，不能宣称场号往返 |
| Text 内嵌节点、段落或容器中的裸文字 | 默认排除并提示人工整理；文字顺序不作保证，原件是完整结构依据 |
| 分集、附录、旁白、音效、音乐及其他非基础类型 | 输出为带中文类型说明的 Action 段落，逐段列出降级；不恢复集关系、稳定对象 ID、版本关系或原文件扩展 |
| 输出预览 | 为带类型标签的可读文字，不是 XML 文件原文；标题/作者写入标题页。分页、字体、版式及打印效果未验收 |

读取上限为 8 MiB、400 万文本字符、64 层节点、10 万节点、5000 个审核项和每项 100 万字符；输出上限为 8 MiB。上限保护不构成对任意文件内存消耗或完整格式安全性的证明。

## 尚未满足的验收

公开编辑器样例与产品流程已有本轮证据。真实编辑器 GUI 打开/另存、完整扩展字段和辅助技术尚未验收；基础接入门槛已解除，完整互操作门保持开放，不将有限基础段落支持写成无损兼容。

本轮曾下载、解包并启动 Fade In 试用版进行本地验证，没有执行安装程序，但未获得有效往返结果。按用户要求已停止，相关下载包、解包工具、程序目录及此次产生的用户配置/缓存均已清理。后续不下载、安装或启动 Fade In；本原型的构建和测试完全不依赖该软件。不得将这次尝试写作兼容性通过证据。

## 复现

在仓库根目录运行，按本机环境替换路径：

```powershell
cmake -S app/prototypes/fdx-exchange-probe -B app/build/fdx-exchange-probe -G Ninja -DCMAKE_CXX_COMPILER="<MinGW>/bin/g++.exe" -DCMAKE_MAKE_PROGRAM="<Ninja>/ninja.exe" -DCMAKE_PREFIX_PATH="<Qt前缀>"
cmake --build app/build/fdx-exchange-probe --parallel 4
ctest --test-dir app/build/fdx-exchange-probe --output-on-failure
python app/prototypes/fdx-exchange-probe/verify_xml.py "app/build/fdx-exchange-probe/samples/<本轮目录>"
```

CTest 日志列出独立 `samples/run-XXXXXX` 目录，保存 `roundtrip.fdx` 与 `expected.json`；每轮新建目录，不覆盖前一轮结果。原型只链接现有 Qt Core，无新增产品依赖或第三方程序发行义务；既有 Qt 许可要求仍适用。
