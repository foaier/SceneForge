# Fountain 基础交换验证

对应 TASK-R002-016/018 的 Fountain 子范围。2026-11-30，按 [Fountain 官方语法](https://fountain.io/syntax/)实现有界 UTF-8 读取与文本输出；独立原型和产品工作进程共用 C++20/Qt Core 源码。没有引入新的产品依赖。

## 验证结果与范围

使用现用 MinGW 13.1.0 / Qt 6.11.2，独立 CTest 1/1 通过（0.61 秒）。原创输入样例产生 14 个待核对项，其中 9 个基础正文段落默认采用；标题页、大纲、注释及删稿共 5 项默认排除，原始文字仍保留。

输出样例含 11 个基础语义段落，原生读回逐段核对场景、动作、角色、括号、对白和转场；覆盖中文角色、混合大小写角色、英文/中文转场、强制动作中的大写行、跨行对白、特殊字符和字面强调符号。另用独立 `fountain-js` 1.2.4 读取输出并核对其实际显示文字，11 段类型/正文一致，4 个唯一正文锚点各出现一次。独立对照发现强制 `> CUT TO:` 会被该库保留多余前缀，现对标准大写 `… TO:` 直接使用原生转场语法，其余转场使用强制标记。

| 内容 | 当前行为与损失说明 |
|---|---|
| 基础场景、动作、角色、对白、括号、转场 | 按空行和上下文识别；支持 `.场景`、`!动作`、`@中文角色`、`> 转场`，所有结果仍需人工核对 |
| 标题页、大纲、分页标记 | 导入保留原文并默认排除，不自动改作品/集信息；输出标题/作者为标题页，分集与附录标题为 `#` 大纲节点，部分软件打印时不显示 |
| 注释、删稿、混合正文、未闭合标记 | 整段保留并默认排除，防止隐藏文字自动进入正文；混合正文须手工提取；未闭合标记单独提示 |
| 双人对白、强调、歌词、居中、缩进 | 双人对白顺序展开并说明同步关系只在原件；强调/歌词/居中标记保留为文字，逐段显示未转换说明；不承诺版式保真 |
| 场次编号 | 导入保留在标题文字中，不建立独立编号字段；导出可按所选稿件顺序生成 `#N#`，遇到已有末尾编号时先提示重新编号，原稿不变 |
| 无法原样交换的段落类型/上下文 | 如独立旁白、音效或没有角色上下文的对白，输出为带类型说明的动作段落；预览逐段列出损失，不能伪称完整语义往返 |
| 内容中含 `[[`、`]]`、`/*` 或 `*/` | 导出前明确拒绝，避免其他编辑器把用户正文隐藏；可调整内容或改用 DOCX |
| 段落、空白与分页 | 连续同类对白可能合并；空行、首尾空白和排版不作一致保证。标题/分集等需要单行，PDF/DOCX 版式模板不作用于 Fountain |
| 结构关系与扩展 | 不输出稳定对象 ID、版本关系、原文件未支持扩展；原件/审核记录继续独立保留。多集导入仍须用分集计划人工分配 |

边界测试还覆盖 UTF-8 BOM、CRLF、转义字符、跨空行注释/删稿、未闭合注释、非法 UTF-8、控制字符、5000 段限额、拒绝覆盖已有文件及源文件不变。读取上限 8 MiB、400 万字符、5000 个候选项，单段 100 万字符；超过上限不返回部分成功。输出最大 8 MiB，另受既有快照限额约束。

独立解析器对照不是 Final Draft GUI 往返或辅助技术验收；没有验证的方言、应用版本不列为已支持。FDX 基础读写已按有限语义接入产品，格式和扩展损失边界见 [FDX 验证记录](../fdx-exchange-probe/README.md)；真实 Final Draft GUI 与完整扩展仍待验收，TASK-R002-016/018 不作无损兼容声明。

## 原生复现

仓库根目录运行，替换本机路径：

```powershell
cmake -S app/prototypes/fountain-exchange-probe -B app/build/fountain-exchange-probe -G Ninja -DCMAKE_CXX_COMPILER="<MinGW>/bin/g++.exe" -DCMAKE_MAKE_PROGRAM="<Ninja>/ninja.exe" -DCMAKE_PREFIX_PATH="<Qt前缀>"
cmake --build app/build/fountain-exchange-probe --parallel 4
ctest --test-dir app/build/fountain-exchange-probe --output-on-failure
```

日志输出本轮 `samples/run-XXXXXX` 目录，包含 `roundtrip.fountain` 和独立核对用的 `expected.json`，每轮创建新目录。产品 CTest 的 `FountainExchangeTests` 复用同一组用例，另有 `DocumentImportTests`、`DocumentExportTests` 和 Qt Quick 用例验证产品流程。

## 独立解析器对照

`fountain-js` 1.2.4 仅用作本地验证，未加入产品或发行包。来源为 [npm 固定发布包](https://registry.npmjs.org/fountain-js/-/fountain-js-1.2.4.tgz)，[源仓库](https://github.com/jonnygreenwald/fountain-js)，MIT 许可，包内 LICENSE 已核对。下载时比对 npm 公布的 SHA-512 integrity，下载包 SHA-256 为 `1f552e426343b68dadc5f723ea5c1fd2486dd65e898bf590462fc62e868d3ebb`。

将该固定包在构建目录解压后运行（需要 Node.js，本机为 24.13.0；不是产品运行依赖）：

```powershell
node app/prototypes/fountain-exchange-probe/verify_external.cjs "<解压目录>/package/dist/index.js" "app/build/fountain-exchange-probe/samples/<本轮目录>"
```

脚本读取独立解析器生成的类型与显示文本，去除仅用于显示的 HTML 标签并解码实体后与期望文字核对；保留正文中的实际 `<标签>`，不以删除用户文字掩盖差异。许可文件及第三方源码只留在构建目录，产品只分发自有读取/写入实现及原有 Qt 依赖。
