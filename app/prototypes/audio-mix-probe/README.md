# 本机 PCM 混音预览原型

用于 RFC-005 / TASK-R005-007 的本机混音基础验证。`src/media/pcmmixer` 只处理已经读取、校验和裁剪的 PCM 片段，不访问文件、不选择服务、不修改原件，已加入产品主构建；音乐／音效的素材登记、来源授权、多候选、场次／镜头、后台混音与共同试听已有产品集成，证据见 RFC-005 任务台账；本原型不能关闭 007 或 AC-VOICE-005/012。

输入支持已验证的 8/16 位、单/双声道、8–96 kHz 整数 PCM；用有界 Blackman 窗 sinc 抗混叠重采样转换到 48 kHz 双声道 16 位预览输出。输入片段起点用整数毫秒，单层音量为 0–4 倍，支持静音。用户标记需要避让对白的声音时，按非静音对白的时间范围降低音量，默认降至 25%，前后各 20 毫秒过渡。避让依据已标记的对白片段范围，不能声称识别了语音或自动判断清晰度。

提供混合前峰值、饱和样本数、输出 RMS、静音输出及多轨时间重叠帧数。RMS 不是 LUFS，样本峰值不是 true peak，时间重叠也不等于不可辨识。超出 16 位范围的结果饱和截断并记录，不能悄悄把截断后的音频报告为“没有削波”。抗混叠滤波数值已按主工程重采样专项验证，详见台账；高精度交付、重采样人工听感、完整专业混音和设备兼容矩阵仍未验收。

本独立内存原型限制为最多 64 个片段、单片段最多 32 MiB、全部输入 PCM 合计最多 64 MiB、输出最多 32 MiB（约 174.76 秒）。无效格式、非法数值、非整帧输入及超限在处理前拒绝；调用方应在工作线程运行，混合每 1024 帧检查取消并丢弃未完成结果。原型不提供设备播放、波形 UI、剪辑时间线或最终混音导出。

产品的 `SoundMixFile` 已采用与原型共用的 `pcmmixrenderer` 分块内核，将所选区间写入临时 PCM 文件并流式试听，不再受原型的 32/64 MiB 内存限额约束。不同原件/解码数据分别合计最多 2 GiB，单原件/解码最多 512 MiB，单次输出最多 2 GiB；范围内最多 64 个片段。仍使用计划位置，重采样现与产品共用带限内核。产品集成证据见 [RFC-005 台账](../../../specs/005-voice-sound/tasks.md)；不能把有限静音设备测试扩大为全部设备或真人听感验收。

复现（现有 Qt/MinGW，不安装额外依赖）：

```powershell
cmake -S app/prototypes/audio-mix-probe -B app/build/audio-mix-probe -G Ninja -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64
cmake --build app/build/audio-mix-probe --parallel 4
ctest --test-dir app/build/audio-mix-probe -V --output-on-failure
```

测试使用自产的常量/斜坡 PCM 数值，在 20 种格式组合中检查输出时长、位置和声道，并核对增益、静音、对白避让过渡、重叠、正/负饱和、RMS、限制及预先取消。测试不播放非静音数值，不读取用户素材；后续补充了工作线程运算期间取消验证；实际混音听感仍待人工验收。首次证据为 `app/build/rfc005-audio-mix-probe-first-20261206.txt`，1/1；后补的非恒定插值和负峰值测试也已通过，最终证据为 `app/build/rfc005-audio-mix-probe-final-20261206.txt`，1/1。

2026-12-06 更新：共用 `pcmresampler`/`pcmmixrenderer` 的带限内核重新构建，`rfc005-resample-probe-first-20261206.txt` 为 1/1。原型的非恒定插值样例改为独立解析正弦参考；主工程另有高频、混叠、镜像、边界和取消测试。本原型的格式/增益/避让/饱和统计继续保留，不代表人工听感通过。
