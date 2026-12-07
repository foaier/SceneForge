import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceClipDialog"
    required property var projects
    property var baseline: ({})
    property var clipData: ({})
    property string mediaType: "video"
    property string localError: ""
    signal saved()
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(650, parent.width - 32); height: Math.min(650, parent.height - 32)
    title: qsTr("调整剪辑片段")
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showClip(state, value, type) {
        baseline = state; clipData = value; mediaType = type; localError = ""
        sourceIn.text = String(value.sourceIn); sourceOut.text = String(value.sourceOut)
        start.text = String(type === "video" ? value.startFrame : value.startSample)
        gain.text = String(value.gainDb || 0); muted.checked = Boolean(value.muted); open()
    }
    function save() {
        var edits = {sourceIn: sourceIn.text, sourceOut: sourceOut.text, start: start.text}
        if (mediaType === "audio") { edits.gainDb = gain.text; edits.muted = muted.checked }
        if (!projects.changeEditSequenceClip(baseline, clipData.id, edits)) { localError = projects.errorMessage; return }
        saved(); close()
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ScrollView {
        id: scroll
        contentWidth: availableWidth; clip: true
        ColumnLayout {
            width: scroll.availableWidth; spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.mediaType === "video"
                    ? qsTr("时间以帧为单位，首帧为 0。源出点不包含在片段内；修改只影响这个剪辑版本。")
                    : qsTr("源入出点使用录音的原采样位置（%1 Hz），序列位置使用 48,000 Hz 采样。音量只影响本片段。").arg(dialog.clipData.sourceSampleRate || 0)
            }
            Label { text: qsTr("源入点（包含）") }
            TextField { id: sourceIn; objectName: "sequenceClipIn"; Layout.fillWidth: true; Accessible.name: qsTr("片段源入点") }
            Label { text: qsTr("源出点（不包含），来源总长 %1").arg(dialog.mediaType === "video" ? (dialog.clipData.sourceFrameCount || 0) : (dialog.clipData.sourceSampleCount || 0)) }
            TextField { id: sourceOut; objectName: "sequenceClipOut"; Layout.fillWidth: true; Accessible.name: qsTr("片段源出点") }
            Label { text: qsTr("在序列中的起点") }
            TextField { id: start; objectName: "sequenceClipStart"; Layout.fillWidth: true; Accessible.name: qsTr("片段序列起点") }
            Label { visible: dialog.mediaType === "audio"; text: qsTr("音量（−60 至 +12 dB）") }
            TextField { id: gain; objectName: "sequenceClipGain"; visible: dialog.mediaType === "audio"; Layout.fillWidth: true; Accessible.name: qsTr("片段音量 dB") }
            CheckBox { id: muted; objectName: "sequenceClipMuted"; visible: dialog.mediaType === "audio"; text: qsTr("静音这个片段"); Accessible.name: text }
            Label { visible: dialog.mediaType === "audio" && Boolean(dialog.clipData.soundCueId)
                Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("对白避让沿用关联声音条目的设置，可在“音乐与音效”中调整。开启后，遇到本剪辑未静音的对白片段时降至 25%，前后各过渡 20 毫秒；仍需试听确认清晰度。")
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#FFB4A9"; text: dialog.localError; visible: text.length > 0 }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "saveSequenceClip"; text: qsTr("保存调整"); enabled: !dialog.projects.audioIoBusy; onClicked: dialog.save() }
        Button { text: qsTr("取消"); onClicked: dialog.close() }
    }
}
