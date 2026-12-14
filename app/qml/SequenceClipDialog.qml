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
    property string positionMode: "frames"
    property var positionModes: []
    property string groupImpact: ""
    property string reviewTrackName: ""
    property double reviewFrame: -1
    readonly property var sequenceRate: baseline.sequence ? baseline.sequence.frameRate : ({numerator: 25, denominator: 1})
    readonly property var sourceRate: clipData.sourceRate || sequenceRate
    signal saved()
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(650, parent.width - 32); height: Math.min(650, parent.height - 32)
    title: qsTr("调整剪辑片段")
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showClip(state, value, type, frame, trackName) {
        baseline = state; clipData = value; mediaType = type; localError = ""
        reviewFrame = Number.isFinite(frame) && Math.floor(frame) === frame ? frame : -1
        reviewTrackName = reviewFrame >= 0 ? String(trackName || "") : ""
        var organization = projects.editSequenceGroups(state)
        groupImpact = (organization.groups || []).filter(function(g) { return g.memberIds.indexOf(value.id) >= 0 }).map(function(g) {
            return g.name + " · " + (g.uses || []).map(function(u) { return (u.episodeTitle || "") + " · " + (u.language || "") + " · " + u.versionName + " / " + u.groupName }).join("；")
        }).join("\n")
        positionMode = "frames"
        var modes = [{key: "frames", label: qsTr("帧数（首帧为 0）")}]
        if (type === "video") {
            for (var mode of [{key:"ndf", label:qsTr("NDF 非丢帧 · HH:MM:SS:FF")}, {key:"df", label:qsTr("DF 丢帧编号 · HH:MM:SS;FF")}]) {
                if (convertPosition("0", sourceRate, "frames", mode.key).ok
                    && convertPosition("0", sequenceRate, "frames", mode.key).ok) modes.push(mode)
            }
        }
        positionModes = modes; displayMode.currentIndex = 0
        sourceIn.text = String(value.sourceIn); sourceOut.text = String(value.sourceOut)
        start.text = String(type === "video" ? value.startFrame : value.startSample)
        gain.text = String(value.gainDb || 0); muted.checked = Boolean(value.muted); resetWindow.checked = false; open()
    }
    function convertPosition(text, rate, fromMode, toMode) {
        return projects.convertSequencePosition(text, rate.numerator, rate.denominator, fromMode, toMode)
    }
    function changePositionMode(index) {
        var nextMode = positionModes[index].key
        var fields = [sourceIn, sourceOut, start], converted = []
        for (var i = 0; i < fields.length; ++i) {
            var result = convertPosition(fields[i].text, i < 2 ? sourceRate : sequenceRate, positionMode, nextMode)
            if (!result.ok) {
                localError = result.error
                displayMode.currentIndex = positionModes.findIndex(function(item) { return item.key === positionMode })
                return
            }
            converted.push(result.text)
        }
        for (var j = 0; j < fields.length; ++j) fields[j].text = converted[j]
        positionMode = nextMode; localError = ""
    }
    function save() {
        var edits = {sourceIn: sourceIn.text, sourceOut: sourceOut.text, start: start.text}
        if (mediaType === "video") {
            for (var key of ["sourceIn", "sourceOut", "start"]) {
                var result = convertPosition(edits[key], key === "start" ? sequenceRate : sourceRate, positionMode, "frames")
                if (!result.ok) { localError = result.error; return }
                edits[key] = result.text
            }
        }
        if (mediaType === "audio") { edits.gainDb = gain.text; edits.muted = muted.checked }
        if (clipData.window && (String(edits.sourceIn) !== String(clipData.sourceIn) || String(edits.sourceOut) !== String(clipData.sourceOut))) {
            if (!resetWindow.checked) { localError = qsTr("修改原生入出点将替换当前拆分选区，请先确认重新取材。"); return }
            edits.resetWindow = true
        }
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
            Label { objectName: "sequenceClipReviewLocation"; Layout.fillWidth: true; visible: dialog.reviewFrame >= 0; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("检查位置：轨道 %1 · 序列帧 %2。下方仍编辑片段的源入出点和序列起点。")
                    .arg(dialog.reviewTrackName).arg(dialog.reviewFrame) }
            Label { Layout.fillWidth: true; visible: dialog.groupImpact.length > 0; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("此片段所属单元及关联版本：\n%1\n修改只作用于当前版本的此片段，其他复用实例保留独立内容。").arg(dialog.groupImpact) }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.mediaType === "video"
                    ? qsTr("源出点不包含在片段内；修改只影响这个剪辑版本。源位置从素材首帧计算，不使用文件嵌入时间码。")
                    : qsTr("源入出点使用录音的原采样位置（%1 Hz），序列位置使用 48,000 Hz 采样。音量只影响本片段。").arg(dialog.clipData.sourceSampleRate || 0)
            }
            ComboBox {
                id: displayMode; objectName: "sequencePositionMode"; visible: dialog.mediaType === "video"
                Layout.fillWidth: true; model: dialog.positionModes; textRole: "label"; Accessible.name: qsTr("片段位置显示模式")
                onActivated: function(index) { dialog.changePositionMode(index) }
            }
            Label {
                visible: dialog.mediaType === "video"; Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("序列帧率 %1/%2；当前模式 %3；素材帧率 %4/%5。DF 只跳过编号，不删除实际帧；23.976 使用 NDF。切换模式保留同一实际帧位置。")
                    .arg(dialog.sequenceRate.numerator).arg(dialog.sequenceRate.denominator)
                    .arg(dialog.positionMode === "frames" ? qsTr("帧数") : dialog.positionMode.toUpperCase()).arg(dialog.sourceRate.numerator).arg(dialog.sourceRate.denominator)
            }
            Label { text: qsTr("源入点（包含）") }
            Label { Layout.fillWidth: true; visible: Boolean(dialog.clipData.retime); wrapMode: Text.Wrap
                text: qsTr("此画面已变速、倒放或定格。在这里可以移动位置；原素材入出点请到“画面变速、倒放与定格”修改，或用精细裁剪保留当前取样关系。") }
            Label { objectName: "sequenceClipWindowInfo"; Layout.fillWidth: true; visible: Boolean(dialog.clipData.window) && !dialog.clipData.retime; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("此片段使用拆分后的播放选区。下面的原生入出点保留原取样范围，用于保持画面和声音连续；移动和调整音量不会改变选区。重新指定原生入出点将以新范围替换选区，并重新计算片段长度。") }
            CheckBox { id: resetWindow; objectName: "resetSequenceClipWindow"; Layout.fillWidth: true; visible: Boolean(dialog.clipData.window) && !dialog.clipData.retime
                text: qsTr("确认按新原生入出点重新取材，替换当前播放选区"); Accessible.name: text
                contentItem: Label { text: parent.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; leftPadding: 40 } }
            TextField { id: sourceIn; objectName: "sequenceClipIn"; Layout.fillWidth: true; readOnly: Boolean(dialog.clipData.retime); Accessible.name: qsTr("片段源入点") }
            Label { text: qsTr("源出点（不包含），来源总长 %1").arg(dialog.mediaType === "video" ? (dialog.clipData.sourceFrameCount || 0) : (dialog.clipData.sourceSampleCount || 0)) }
            TextField { id: sourceOut; objectName: "sequenceClipOut"; Layout.fillWidth: true; readOnly: Boolean(dialog.clipData.retime); Accessible.name: qsTr("片段源出点") }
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
