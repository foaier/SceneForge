# Windows 本机语音原型

使用当前系统已安装的 Microsoft 桌面声音，通过 SAPI 输出真实 WAV。只访问系统语音组件，不安装声音或第三方生成工具。产品实现位于 `src/platform/nativespeech.*`，单句/批量集成及完整证据见 [RFC-005 任务台账](../../../specs/005-voice-sound/tasks.md)。

构建需要现有 Qt Core、C++20 和 Windows SDK/MinGW 的 SAPI 导入库：

```powershell
cmake -S app/prototypes/speech-probe -B app/build/speech-probe -G Ninja -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64
cmake --build app/build/speech-probe -j 4
ctest --test-dir app/build/speech-probe --output-on-failure
```

本机实际枚举到 Huihui Desktop（zh-CN）和 Zira Desktop（en-US）。只允许已核验的系统 token、Microsoft Vendor 与桌面引擎 CLSID，不把任意已注册 SAPI 插件当作离线后端。执行时再次比较完整声音身份。

2026-12-06 最终原型 `app/build/rfc005-speech-probe-final-20261206.txt` 为 **1/1**，1.18 秒。验证中英文真实非静音 PCM、语速变化、字面 XML、声音身份变化拒绝、已有目标/生成期间出现目标不覆盖、进度回调异常、预先/执行中取消、字符及语速范围。文件仅写测试临时目录，测试不播放生成语音；这不是人耳质量、语言流利度或商业许可验收。

初始链接失败来自 MinGW 导入库未导出 `SPDFID_WaveFormatEx`；实现改用本机 SDK 核实的 Wave GUID 常量。首轮实际输出失败来自 `SPFM_CREATE` 不支持 WAV，改为独占临时目录内 `SPFM_CREATE_ALWAYS`，最后通过不覆盖复制发布；没有对用户目标启用覆盖。失败日志保留在 `app/build/rfc005-speech-probe-first-build-20261206.txt` 和 `rfc005-speech-probe-first-20261206.txt` 等记录。

本原型验证的无计划入口固定使用 `SPF_IS_NOT_XML`，只向文件输出；生成不打开扬声器。新增的可选逐句控制另见 [朗读控制原型](../speech-expression-probe/README.md)，不改变本原型的普通文字范围。64 MiB/60 秒边界请求停止，取消仍需等待系统调用返回。16 kHz 单声道 16 位 WAV 输出完成后重新探测格式。旧目录、原始文件、用户正文不会被写进诊断日志。
