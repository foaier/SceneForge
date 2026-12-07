# Windows 本机音频解码验证

RFC-005 / TASK-R005-004 使用 Windows Media Foundation 读取单音轨 MP3、AAC/ADTS 和 M4A/AAC，再生成临时 16 位 PCM WAV。调用隔离在 `src/platform/nativeaudiodecoder`；无需安装或分发新的编解码库，不替代 FFmpeg、专业媒体引擎或跨平台后端决策。

## 已验证范围

2026-12-06，Windows 11、Qt 6.11.2、MinGW 13.1.0：原型 CTest 1/1，记录 `app/build/rfc005-native-audio-probe-final-20261206.txt`。

| 输入 | 样例与结果 |
|---|---|
| PCM WAV | 原创 16 kHz 单声道 16 位、800 ms 静音；输出逐字节一致 |
| M4A/AAC | Windows 系统编码器生成原创 48 kHz 双声道静音；解码 1002 ms |
| AAC/ADTS | 同上；解码 1002 ms |
| MP3 | 原创 MPEG-1 Layer III 静音帧，128 kbit/s、44.1 kHz、双声道；40 帧解码 1032 ms |
| 异常 | 损坏文件、已有目标、取消后的不完整文件清理、原件不变 |

系统 MP3 编码器通过 Sink Writer 创建样例失败，不能记录为支持编码；MP3 **读取**改用明确结构的原创静音帧独立验证。不播放测试噪声，不使用用户录音。静音数值检查不代表真人听感、VBR/无缝播放、全部编码档次或所有 Windows 机器的兼容性。

输入和解码后的文件均最多 512 MiB；只接收本机文件流，拒绝多音轨、包含画面的文件、格式切换和时间间隙。解码后的采样率限定 8–96 kHz、单／双声道；实际已验证组合以上表为准。系统不具备对应组件时返回具体错误，不下载解码器。取消在系统调用之间检查，不承诺立即中断系统调用。

产品保留压缩原件和 SHA-256；导入时解码测量实际采样信息，试听时从已完整校验的临时副本解码，拒绝与登记结果不符的采样结构。片段用解码后的整数采样帧表达。解码延迟/填充保留在实际解码时长中，不按容器时长推断精确视频同步。临时副本正常结束、失败、取消时清理；异常进程终止后的临时空间回收另需完善。

## 复现

```powershell
cmake -S app/prototypes/native-audio-probe -B app/build/native-audio-probe -G Ninja -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_MAKE_PROGRAM=E:/Qt/Tools/Ninja/ninja.exe -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64
cmake --build app/build/native-audio-probe --parallel 3
ctest --test-dir app/build/native-audio-probe -V --output-on-failure
```

产品专项见 `NativeRecordingTests` 与 [RFC-005 台账](../../../specs/005-voice-sound/tasks.md)，包含原件保留、精确范围、分块试听、取消、保存失败回滚/副本清理、资料包恢复和混音。没有真实服务调用；尚不支持压缩音频编码导出。
