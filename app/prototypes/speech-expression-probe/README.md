# 系统声音朗读控制原型

本原型只使用本机已安装的 Microsoft Huihui Desktop（zh-CN）和 Zira Desktop（en-US），输出独占临时目录中的 WAV，不播放、不安装、不请求外部服务。核对当前 Windows SDK `10.0.26100.0/um/sapi.h` 的 `SPF_IS_XML`、`SPF_PARSE_SAPI`、`SPVPITCH` 和 `SPVSTATE`，以实际系统输出验证 SAPI 的 `<pitch absmiddle>`、`<emph>`、`<silence msec>` 行为。

```powershell
cmake -S app/prototypes/speech-expression-probe -B app/build/speech-expression-probe -G Ninja -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64
cmake --build app/build/speech-expression-probe -j 2
ctest --test-dir app/build/speech-expression-probe -V
```

2026-12-06 原型实际结果：加入句前 600 ms 与句后 800 ms 停顿后，中文比无控制输出长 1395 ms，英文长 1400 ms；两端对应区间均为零采样。中文自动相关法估计的有声窗口基频中位数在低/默认/高音高下约为 170/203/250 Hz，英文约为 133/168/211 Hz。该估计只用于验证参数实际改变输出，不用于音高交付指标或角色身份判断。强调改变两种声音的 PCM，中文本例还明显变长，强调强度和自然度须试听。

原型明确转义的“标签文本”与普通文本输出一致，未把正文解释为停顿指令。探索入口仅有本文件写死的标签；产品入口使用 `SpeechPlan` 的有界结构和 `QXmlStreamWriter`，所有原文/替代读法均写为字符数据，不接受用户自定义 XML、文件引用或网络来源。原有无计划入口继续 `SPF_IS_NOT_XML`。

最终原型证据 `app/build/rfc005-expression-probe-final-20261206.txt`；产品生成、迁移、用户确认和界面验收分别见 RFC-005 任务台账。引擎响应参数不等于人物情绪表演、自然发音或商业使用许可。

后续排查产品测试发现：Huihui 在同进程首次普通合成与再次合成相同台词时可能输出不同 PCM，本例长度均为 65280 字节，相对 RMS 差约 0.251；再次普通合成与中性计划输出相同。Zira 本例均相同。证据 `app/build/rfc005-expression-neutral-measure-20261206.txt` **1/1**，3.86 秒，包含原生入口与固定标签对照。不能把这种引擎初始化差异归因于音高参数，也不承诺每次合成逐字节可复现。产品参数测试先完成一次真实普通合成，再对比固定样例的中性计划、替代读法；精确 PCM 判定没有放宽为“有输出即可”。
