# 本机 PCM WAV 探测与试听原型

用于 RFC-005 / TASK-R005-004 的基础兼容性验证。该原型复用 `src/media/waveaudio` 和隔离的 Windows 系统输出适配 `src/platform/pcmaudiooutput`。产品已另外接入录音候选、后台导入与有限对白试听，证据见 [RFC-005 台账](../../../specs/005-voice-sound/tasks.md)；本文件只描述独立原型的验证范围。原型不替代计划中的 FFmpeg/ffprobe 适配，也不选择 RFC-006 专业剪辑引擎。

## 实际范围

| 能力 | 当前状态 |
|---|---|
| RIFF/WAVE 整数 PCM 8/16 位、单/双声道 | 元数据与片段读取已验证 |
| 8、16、44.1、48、96 kHz | 上述每种声道/位深组合均由生成样例验证 |
| 按采样帧读取片段 | 已验证整帧对齐、越界/空范围拒绝、原件字节不变 |
| 中文、空格、特殊符号路径 | 已验证；不经 shell 处理路径 |
| Windows 默认音频设备输出 | 16 kHz、单声道、16 位静音样例验证自然完成、停止、再次播放 |
| 其他 PCM 格式的实际设备输出 | 未逐格式验证，设备不支持时返回错误 |
| 真人录音听感、听感质量、口音/对白清晰度 | 待人工试听，不以静音设备测试替代 |
| MP3/AAC/M4A、浮点/24 位 PCM、WAVE extensible、RF64、多声道 | 本原型不支持；不得据可导入文件推断可播放 |
| 混音、口型、多角色顺序试听、音频候选管理 | 不在本原型范围；产品进度另见任务台账 |

探测只读取格式与块头，单文件最多 512 MiB、最多 4096 个块，校验 RIFF 声明长度、边界、对齐、采样参数及重复块。片段读取最多 32 MiB，范围用整数采样帧表示。读取时再次核对结构，但结构比较不能识别同格式同长度的内容替换；接入作品资产时还必须复核作品登记的摘要。产品需要在工作线程读取，并在作品/目标变化或用户取消后丢弃过期结果。

Windows 输出通过系统 WinMM `waveOut` 队列工作，不需要额外安装或分发解码库。QObject 定时检查完成状态；停止先归还缓冲区再关闭设备，设备清理失败返回错误并保留缓冲区，阻止启动新试听。该适配只面向有限只读试听，不代表实时混音、专业时间线或跨平台播放方案已确定。

## 复现

使用现有 Qt 6.11.2 / MinGW 13.1.0 工具链：

```powershell
cmake -S app/prototypes/audio-probe -B app/build/audio-probe -G Ninja -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64
cmake --build app/build/audio-probe --parallel 4
ctest --test-dir app/build/audio-probe -V --output-on-failure
```

所有样例在临时目录中自行生成，不读取用户录音。实际设备部分只输出静音，若设备不可用会打印 `DEVICE_UNAVAILABLE`；CTest 通过但出现该标记时，只能记录解析测试通过，不能记录设备输出通过。

2026-12-06 本机 Windows 11：构建成功，CTest 1/1，通过日志同时出现解析和 Windows 设备两项 `PASS`，没有 `DEVICE_UNAVAILABLE`。首次证据：`app/build/rfc005-audio-probe-first-20261206.txt`；补充设备清理失败信号后的最终证据：`app/build/rfc005-audio-probe-final-20261206.txt`。产品集成证据另见任务台账；人工听感仍待验收。


2026-12-06 补充：产品已在此原型之外接入长录音分块试听及 Windows 原生压缩音频解码；上表只限定本原型。产品实际范围与验证见 [原生音频原型](../native-audio-probe/README.md) 和 RFC-005 台账。
