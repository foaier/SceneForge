#include "mediacompatibility.h"

namespace sceneforge::media {
QVariantList mediaSupportMatrix()
{
    QVariantList rows;
    const auto row = [&](const QString& scope, MediaSupportStatus status, const QString& description) {
        rows.append(QVariantMap{{"scope", scope}, {"status", mediaSupportKey(status)},
            {"statusLabel", mediaSupportLabel(status)}, {"description", description}});
    };
    row(QStringLiteral("本机容器与媒体流"), MediaSupportStatus::Pending,
        QStringLiteral("当前可登记 MP4／MOV／M4V／MKV 视频及 WAV／MP3／M4A／AAC 声音，再检查容器流清单。容器可读不代表所有编码或流可编辑；每个选定视频／声音流需完整解码。内嵌字幕流可识别，尚不能直接提取。"));
    row(QStringLiteral("视频剪辑及预览"), MediaSupportStatus::Supported,
        QStringLiteral("仅对实际核验通过的连续、逐行、固定帧率、偶数宽高 8／10 位 YUV420 视频开放；SDR Rec.709，色彩范围、色度位置和像素比例必须已知。具体编码以本文件实际检查为准，不按后缀放行。"));
    row(QStringLiteral("素材帧率与适配"), MediaSupportStatus::Limited,
        QStringLiteral("检查范围 1–240 fps，有理数分母不超过 1001。版本之间按时间重复／抽取源帧，不做运动插值。高于 60 fps 不保证实时播放；可变或未知帧率暂不能逐帧编辑，请先另存并核验固定帧率副本。"));
    row(QStringLiteral("尺寸与高分辨率"), MediaSupportStatus::Limited,
        QStringLiteral("解码宽高各 16–8192，像素总数不超过 8192×4320；视频宽高需为偶数。高于 UHD 需确认资源限制。预览缩小并按比例留边，放大不增加细节；这是处理边界，不是最大规格实时性能保证。"));
    row(QStringLiteral("色彩与 HDR"), MediaSupportStatus::Limited,
        QStringLiteral("SDR 709 与 BT.2020 HLG／PQ 可转换为 sRGB 显示。HDR 使用固定 1000 nit 峰值假定，高光／饱和度可能改变，需操作前确认。色彩未知保持待确认，其他色彩组合不支持；尚不保证成片色彩输出。"));
    row(QStringLiteral("声音剪辑与混音"), MediaSupportStatus::Supported,
        QStringLiteral("连续、起止已知的 8–96 kHz 单／双声道，可实际解码后按原采样裁剪并重采样到 48 kHz。单声道双侧播放；双声道转单声道需确认可能的反相抵消。压缩填充需要试听裁点。"));
    row(QStringLiteral("高采样率与多声道检查"), MediaSupportStatus::Limited,
        QStringLiteral("属性探测可读取至 192 kHz、8 声道；超过 96 kHz 或 2 声道不能直接加入当前剪辑。可保留原件并另存 8–96 kHz 单／双声道副本。"));
    row(QStringLiteral("静态图片"), MediaSupportStatus::Limited,
        QStringLiteral("PNG／JPEG，单图不超过 32 MiB、1600 万像素；应用文件方向，保留透明度并等比适配。色彩描述缺失时须明确确认按 sRGB 解释，原始色彩继续记为未知。动画／多帧图片及 APNG 不作为静态图处理。"));
    row(QStringLiteral("单个视频／声音文件"), MediaSupportStatus::Limited,
        QStringLiteral("素材登记可接收至 20 GiB，但当前实际核验／剪辑单件最多 2 GiB、256 个媒体流；独立完整核验默认期限为 120 秒，超过期限保留未知，不能用部分扫描证明完整支持。可另存分段副本后逐段检查。"));
    row(QStringLiteral("单次预览来源规模"), MediaSupportStatus::Limited,
        QStringLiteral("单次最多 512 个来源，原件、图片、声音解码缓存及所选代理封存合计 8 GiB。预览计划最多 2 GiB，画面分块最多 128 帧／512 MiB。达到资源上限会拒绝本次任务，可缩短区间或减少来源。"));
    row(QStringLiteral("单集与时间线规模"), MediaSupportStatus::Limited,
        QStringLiteral("结构上限为 24 小时、128 条媒体／图形轨、10000 个媒体／图形片段；另有字幕限制。上限用于拒绝越界，不表示这些组合均能实时处理；长集和复杂工程仍需实际性能验收。"));
    row(QStringLiteral("作品总素材容量"), MediaSupportStatus::Pending,
        QStringLiteral("尚未给出全部作品、所有版本与历史的可保证容量；单次预览限额不等于项目总容量保证。请检查磁盘空间并保留独立备份。"));
    row(QStringLiteral("视频代理生成与管理"), MediaSupportStatus::Limited,
        QStringLiteral("实际核验通过的视频可确认生成长边上限 320／640／1280／1920 的代理，保留帧序、帧率、位深、色彩和显示比例。当前封装不支持约分后分子超过 30000 的帧率（例如 60000/1001），这些素材可用原件预览。单件最多 2 GiB，目录最多 8 GiB／4096 项；可检查失效和缺失，重连只接受与登记完全一致的副本。"));
    row(QStringLiteral("代理预览与原件切换"), MediaSupportStatus::Limited,
        QStringLiteral("预览默认使用原件，也可选择已核验代理；停止后在同一区间重新准备另一来源。每次仍核验原件及代理，缺失／变化时停止；声音、字幕、源帧取样及剪辑历史保持。此为有界预渲染预览，不承诺实时切换或离线原件播放。"));
    row(QStringLiteral("剪辑版本成片导出"), MediaSupportStatus::Limited,
        QStringLiteral("已核验的当前剪辑版本可导出 MP4/H.264（OpenH264）+ AAC 成片，或完整时间线的 PCM WAV 混音。MP4 为 48 kHz 单／双声道及 Rec.709，输出长边 720–3840、画面总量不超过 UHD、最高 60 fps；源帧按时间重复／抽取，不作运动插值。WAV 为 48 kHz、16 位、项目声道数，暂存与输出最多 2 GiB。每个源文件最多 8 GiB；序列最长 24 小时、MP4 成片最多 8 GiB。输出逐项完整复核，再发布文件及来源／授权登记状态 JSON。有限支持来源逐项确认；错误／取消不发布部分文件，已有目标不覆盖。当前不是独立素材批量转换、声音／字幕提取、原格式回写或无损视频交付；真实长片速度和设备色彩另作性能／人工验收。"));
    row(QStringLiteral("其他不支持的输入"), MediaSupportStatus::Unsupported,
        QStringLiteral("不跟随媒体中的外部地址，不处理网络播放列表。当前不处理隔行、方向变换、解码裁边或其他像素格式的视频；请保留原件并生成符合以上范围的独立副本。"));
    return rows;
}
} // 命名空间 sceneforge::media
