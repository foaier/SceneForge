import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "audioSignalCheckDialog"
    required property var checker
    required property var audio
    property string ownerId: ""
    property string candidateId: ""
    title: qsTr("声音片段信号检查")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(790, parent.width - 32); height: Math.min(790, parent.height - 32); closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"; palette.base: "#1E2023"
    palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function showCheck(kind, owner, candidate) {
        if (checker.busy || !checker.prepare(kind, owner, candidate)) return
        ownerId = owner; candidateId = candidate; open()
    }
    function db(value, unit) { return value === null || value === undefined ? qsTr("无信号（−∞）") : Number(value).toFixed(2) + " " + (unit || "dBFS") }
    function seconds(frame) { return (Number(frame) / (checker.report.sampleRate || 1)).toFixed(3) }
    onClosed: { checker.reset(); audio.cancel() }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; objectName: "audioSignalScroll"; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: (dialog.checker.selection.title || "") + qsTr(" · 已保存的源音频片段") }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("测量原录音片段，不应用条目的混音音量、静音或避让设置。不会修改音频、授权或采用状态；调整片段后请重新打开检查。") }
                Label {
                    objectName: "audioSignalRange"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: dialog.checker.selection.format ? qsTr("原录音范围：%1–%2 秒；%3 声道，%4 Hz")
                        .arg((dialog.checker.selection.firstFrame / dialog.checker.selection.format.sampleRate).toFixed(3))
                        .arg((dialog.checker.selection.endFrame / dialog.checker.selection.format.sampleRate).toFixed(3))
                        .arg(dialog.checker.selection.format.channels).arg(dialog.checker.selection.format.sampleRate) : ""
                }
                Flow {
                    Layout.fillWidth: true; spacing: 8
                    Button { objectName: "startAudioSignalCheck"; text: qsTr("检查已保存片段"); enabled: !dialog.checker.busy && !dialog.audio.busy; Accessible.name: text; onClicked: dialog.checker.start(); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                    Button { objectName: "previewSignalCandidate"; text: qsTr("试听已保存片段"); enabled: !dialog.checker.busy && !dialog.audio.busy && !!dialog.checker.report.checkedAt; Accessible.name: text; onClicked: dialog.audio.preview(dialog.ownerId, dialog.candidateId); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                    Button { objectName: "stopSignalPreview"; text: qsTr("停止试听"); enabled: dialog.audio.busy; onClicked: dialog.audio.cancel(); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                }
                ProgressBar { Layout.fillWidth: true; visible: dialog.checker.busy; from: 0; to: 100; value: dialog.checker.progress; Accessible.name: qsTr("声音片段测量进度") }
                Label { objectName: "audioSignalResult"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"; text: dialog.checker.report.checkedAt ? qsTr("已完成测量，共 %1 条提示；结果是检查时的快照。外部文件变化后请重新检查。").arg(dialog.checker.report.findings.length) : qsTr("尚无完整测量结果。") }
                Label {
                    objectName: "audioSignalIntegratedLoudness"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    visible: Boolean(dialog.checker.report.checkedAt)
                    text: dialog.checker.report.integratedLoudnessAvailable
                        ? qsTr("综合响度（BS.1770-4）：%1 LUFS；门限后 %2 个分析窗。")
                            .arg(Number(dialog.checker.report.integratedLufs).toFixed(2))
                            .arg(dialog.checker.report.loudnessBlocks)
                        : qsTr("综合响度（BS.1770-4）：区间不足 400 ms 或没有达到绝对／相对门限的有效分析窗。")
                }
                Repeater {
                    model: dialog.checker.report.channels || []
                    delegate: Frame {
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        background: Rectangle { color: "#222428"; border.color: "#3A3D42"; radius: 5 }
                        ColumnLayout {
                            anchors.fill: parent
                            Label { text: modelData.label; font.bold: true }
                            TextArea {
                                objectName: "audioSignalChannel_" + index; Layout.fillWidth: true; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                                Accessible.name: modelData.label + qsTr("信号测量值"); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                                text: qsTr("采样峰值：%1\n4×真峰值估计：%2\n平均电平（RMS）：%3\nK 加权未门限声道估计：%4\n达到或超过满幅：%5 个采样；其中超过 ±1：%6 个\n不高于 −60 dBFS：%7% 的采样帧\n最长连续低电平区间：%8")
                                    .arg(dialog.db(modelData.peakDbfs)).arg(dialog.db(modelData.truePeakDbtp, "dBTP"))
                                    .arg(dialog.db(modelData.rmsDbfs)).arg(modelData.kWeightedLufs === undefined || modelData.kWeightedLufs === null ? qsTr("无有效声道能量") : Number(modelData.kWeightedLufs).toFixed(2) + " LUFS")
                                    .arg(modelData.fullScaleSamples).arg(modelData.overScaleSamples)
                                    .arg((100 * modelData.quietFrames / dialog.checker.report.frameCount).toFixed(1))
                                    .arg(modelData.longestQuietFrames > 0 ? dialog.seconds(modelData.longestQuietStartFrame) + "–" + dialog.seconds(modelData.longestQuietStartFrame + modelData.longestQuietFrames) + qsTr(" 秒（原录音坐标）") : qsTr("无"))
                            }
                        }
                    }
                }
                Repeater {
                    model: dialog.checker.report.findings || []
                    delegate: TextArea {
                        required property var modelData
                        Layout.fillWidth: true; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                        text: modelData.message; color: "#D8B575"; Accessible.name: text; onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                    }
                }
                TextArea {
                    objectName: "audioSignalLimits"; Layout.fillWidth: true; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; color: "#A5A8AE"
                    text: qsTr("低电平提示采用片段 RMS 低于 −50 dBFS；连续低电平采用每个采样绝对值不高于 −60 dBFS 且持续至少 1 秒。综合响度按 ITU-R BS.1770-4／EBU R128，对单／双声道执行 K 加权、400 ms 分析窗、75% 重叠及 −70 LUFS／相对 −10 LU 门限；短于 400 ms 或全静音时不提供综合值。各声道数字仅供诊断，不是标准的独立响度结论。4×三次插值真峰值仍为估计。停顿和弱环境声可能有意如此，必须试听复核；不能据此判定对白掩蔽或清晰度，无提示也不等于声音验收通过。")
                    Accessible.name: qsTr("信号检查范围与阈值说明"); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.checker.message; Accessible.name: text }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: dialog.audio.busy; text: dialog.audio.message; Accessible.name: text }
        Flow {
            Layout.fillWidth: true; spacing: 8
            Button { objectName: "cancelAudioSignalCheck"; text: qsTr("取消检查"); enabled: dialog.checker.busy; Accessible.name: text; onClicked: dialog.checker.cancel() }
            Button { objectName: "closeAudioSignalCheck"; text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
        }
    }
}
