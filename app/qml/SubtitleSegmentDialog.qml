import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

pragma ComponentBehavior: Bound

Dialog {
    id: dialog
    objectName: "subtitleSegmentDialog"
    required property var projects
    required property var previewController
    property var baseline: ({})
    property var segment: ({})
    property string localError: ""
    property bool creating: false
    property string segmentKind: "dialogue"
    readonly property string lengthHint: {
        const start = Number(startTime.text)
        const end = Number(endTime.text)
        const duration = end - start
        if (!isFinite(start) || !isFinite(end) || duration <= 0) return ""
        const source = subtitleText.text || ""
        let characters = 0
        for (let index = 0; index < source.length; ++index) {
            const code = source.charCodeAt(index)
            if (code >= 0xD800 && code <= 0xDBFF && index + 1 < source.length) {
                const next = source.charCodeAt(index + 1)
                if (next >= 0xDC00 && next <= 0xDFFF) ++index
            }
            ++characters
        }
        const limit = Math.floor(duration * 20 / 1000)
        if (characters <= limit) return ""
        const rate = (characters * 1000 / duration).toFixed(1)
        return qsTr("产品建议：约 %1 字符/秒；按 20 字符/秒估算，第 %2 个字符起超出建议。可缩短文本、延长时长或拆分。")
            .arg(rate).arg(limit + 1)
    }
    property bool unsaved: subtitleText.text !== (segment.text || "")
        || startTime.text !== String(segment.startMilliseconds) || endTime.text !== String(segment.endMilliseconds)
        || speakerInput.text !== (segment.speakerLabel || "") || segmentKind !== (segment.kind || "dialogue")
    signal inspectLine(string lineId)
    title: qsTr("编辑字幕与对应关系")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(760, parent.width - 32); height: Math.min(690, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18 }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    function showSegment(trackId, segmentId) {
        var snapshot = projects.subtitleTrackSnapshot(trackId)
        if (!snapshot.track) return
        var found = snapshot.track.segments.find(item => item.id === segmentId)
        if (!found) return
        baseline = snapshot; segment = found; localError = ""; creating = false; segmentKind = found.kind || "dialogue"
        subtitleText.text = found.text; startTime.text = String(found.startMilliseconds); endTime.text = String(found.endMilliseconds)
        speakerInput.text = found.speakerLabel || ""
        splitAt.text = String(Math.floor((found.startMilliseconds + found.endMilliseconds) / 2)); splitSecondText.text = ""
        mergeText.text = found.text
        confirmation.checked = false
        open(); subtitleText.forceActiveFocus()
    }
    function showNewSegment(trackId) {
        var snapshot = projects.subtitleTrackSnapshot(trackId)
        if (!snapshot.track) return
        baseline = snapshot; segment = ({trackId: trackId, text: "", startMilliseconds: 0, endMilliseconds: 1000,
            speakerLabel: "", kind: "dialogue", independent: true}); localError = ""; creating = true; segmentKind = "dialogue"
        subtitleText.text = ""; startTime.text = "0"; endTime.text = "1000"; speakerInput.text = ""
        splitSecondText.text = ""; confirmation.checked = false
        open(); subtitleText.forceActiveFocus()
    }
    function save() {
        if (!/^[0-9]+$/.test(startTime.text) || !/^[0-9]+$/.test(endTime.text)) { localError = qsTr("起止时间必须为非负整数毫秒。"); return }
        var values = {text: subtitleText.text, startMilliseconds: Number(startTime.text), endMilliseconds: Number(endTime.text),
            speakerLabel: speakerInput.text, kind: segmentKind}
        var saved = creating ? projects.createSubtitleSegment(baseline, values)
            : projects.saveSubtitleSegment(baseline, segment.id, values, confirmation.checked)
        if (saved) close()
        else localError = projects.errorMessage
    }
    DialoguePreviewDialog { id: picturePreview; objectName: "subtitlePreviewDialog"; projects: dialog.projects; preview: dialog.previewController }
    Dialog {
        id: removal
        objectName: "removeSubtitleConfirmation"
        title: qsTr("移除此字幕段？")
        modal: true; parent: Overlay.overlay; anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label { text: qsTr("只移除字幕段，原对白和录音保留。"); padding: 12 }
        onAccepted: { if (dialog.projects.removeSubtitleSegment(dialog.baseline, dialog.segment.id)) dialog.close(); else dialog.localError = dialog.projects.errorMessage }
    }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll
            Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label { Layout.fillWidth: true; text: (dialog.baseline.track ? dialog.baseline.track.language + " · " + dialog.baseline.track.coordinateLabel : ""); textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#D8B575" }
                Button {
                    objectName: "previewSubtitlePicture"; text: qsTr("字幕与音画预览…"); Accessible.name: text
                    enabled: !dialog.creating && !dialog.unsaved && !dialog.previewController.busy
                    onClicked: {
                        dialog.localError = picturePreview.showSubtitle(dialog.baseline.track.id, dialog.segment.id)
                            ? "" : qsTr("当前字幕无法打开预览，请停止已有预览并重新打开字幕。")
                    }
                    onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = 0
                }
                Label { visible: dialog.unsaved; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"; text: qsTr("请先保存字幕修改，再重新打开预览。"); }
                Label { text: qsTr("字幕正文") }
                TextArea {
                    id: subtitleText; objectName: "subtitleText"; Accessible.name: qsTr("字幕正文")
                    Keys.onTabPressed: event => { FocusNavigation.advance(subtitleText, true); event.accepted = true }
                    Keys.onBacktabPressed: event => { FocusNavigation.advance(subtitleText, false); event.accepted = true }
                    Layout.fillWidth: true; Layout.minimumHeight: 90; wrapMode: TextEdit.Wrap; selectByMouse: true
                    onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 8)
                }
                Label {
                    objectName: "subtitleLengthHint"
                    Layout.fillWidth: true
                    visible: dialog.lengthHint.length > 0
                    text: dialog.lengthHint
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    color: "#D8B575"
                }
                Label { text: qsTr("字幕用途") }
                ComboBox {
                    id: kindChoice; objectName: "subtitleKind"; Layout.fillWidth: true
                    model: [qsTr("对白字幕"), qsTr("逐字稿字幕"), qsTr("无障碍描述字幕"), qsTr("简洁发布字幕")]
                    currentIndex: Math.max(0, ["dialogue", "transcript", "accessibility", "publishing"].indexOf(dialog.segmentKind))
                    Accessible.name: qsTr("字幕用途")
                    onActivated: function(index) { dialog.segmentKind = ["dialogue", "transcript", "accessibility", "publishing"][index] }
                }
                Label { text: qsTr("说话人标识（不确定时留空并待确认）") }
                TextField { id: speakerInput; objectName: "subtitleSpeaker"; Layout.fillWidth: true; Accessible.name: qsTr("字幕说话人标识"); selectByMouse: true }
                Label { text: qsTr("开始时间（毫秒）") }
                TextField { id: startTime; objectName: "subtitleStart"; Accessible.name: qsTr("字幕开始时间，毫秒"); Layout.fillWidth: true; selectByMouse: true; onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 40) }
                Label { text: qsTr("结束时间（毫秒）") }
                TextField { id: endTime; objectName: "subtitleEnd"; Accessible.name: qsTr("字幕结束时间，毫秒"); Layout.fillWidth: true; selectByMouse: true; onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 40) }
                Label {
                    visible: !dialog.creating
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("创建／上次确认时的台词：") + (dialog.segment.sourceSnapshot ? dialog.segment.sourceSnapshot.text || qsTr("未保留") : "")
                }
                Label {
                    visible: !dialog.creating
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("当前表演台词：") + (dialog.segment.currentSource ? dialog.segment.currentSource.text || qsTr("来源不可用") : "")
                }
                Label {
                    visible: !dialog.creating
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: {
                        var source = dialog.segment.currentSource
                        if (!source || !source.sampleRate) return qsTr("当前录音位置无法确定。")
                        return qsTr("录音时间：") + source.placementMilliseconds + "–" + (source.placementMilliseconds + Math.ceil((source.endFrame - source.firstFrame) * 1000 / source.sampleRate)) + qsTr(" 毫秒；说话人：") + dialog.segment.speaker
                    }
                }
                Label { Layout.fillWidth: true; text: (dialog.segment.message || "") + (dialog.segment.differences ? "；" + dialog.segment.differences : ""); wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575" }
                CheckBox {
                    id: confirmation; objectName: "confirmSubtitle"; Layout.fillWidth: true
                    visible: !dialog.creating && !dialog.segment.independent
                    text: qsTr("已核对本次字幕文字、时间与当前录音的对应关系")
                    Accessible.name: text
                    contentItem: Label { text: confirmation.text; leftPadding: confirmation.indicator.width + 8; wrapMode: Text.Wrap; verticalAlignment: Text.AlignVCenter }
                    onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 80)
                }
                Button { objectName: "listenSubtitleDialogue"; visible: !dialog.creating && !dialog.segment.independent; text: qsTr("打开关联对白与录音试听"); Accessible.name: text; onClicked: dialog.inspectLine(dialog.segment.dialogueId); onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 100) }
                GroupBox {
                    Layout.fillWidth: true; visible: !dialog.creating
                    title: qsTr("拆分或合并")
                    ColumnLayout {
                        anchors.fill: parent
                        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("拆分会将当前字幕分为两段；合并会与下一段合并。两项操作都会要求重新复核配音关系。") }
                        TextField { id: splitAt; objectName: "subtitleSplitAt"; Layout.fillWidth: true; Accessible.name: qsTr("拆分位置，毫秒") }
                        TextField { id: splitSecondText; objectName: "subtitleSplitSecondText"; Layout.fillWidth: true; Accessible.name: qsTr("拆分后的第二段文字"); placeholderText: qsTr("第二段字幕文字") }
                        Button { objectName: "splitSubtitle"; text: qsTr("在指定位置拆分"); Accessible.name: text; enabled: /^[0-9]+$/.test(splitAt.text) && splitSecondText.text.trim().length > 0
                            onClicked: { if (dialog.projects.splitSubtitleSegment(dialog.baseline, dialog.segment.id, Number(splitAt.text), subtitleText.text, splitSecondText.text)) dialog.close(); else dialog.localError = dialog.projects.errorMessage } }
                        TextArea { id: mergeText; objectName: "subtitleMergedText"; Layout.fillWidth: true; Layout.minimumHeight: 64; Accessible.name: qsTr("合并后的字幕文字")
                            Keys.onTabPressed: event => { FocusNavigation.advance(mergeText, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(mergeText, false); event.accepted = true }
                        }
                        Button { objectName: "mergeSubtitleNext"; text: qsTr("与下一段合并"); Accessible.name: text
                            onClicked: { if (dialog.projects.mergeSubtitleWithNext(dialog.baseline, dialog.segment.id, mergeText.text)) dialog.close(); else dialog.localError = dialog.projects.errorMessage } }
                    }
                }
            }
        }
        Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.localError; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#EF9A9A" }
        RowLayout {
            Button { objectName: "removeSubtitle"; visible: !dialog.creating; text: qsTr("移除字幕段"); Accessible.name: text; onClicked: removal.open() }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("取消"); Accessible.name: text; onClicked: dialog.close() }
            Button { objectName: "saveSubtitle"; text: qsTr("保存修订"); Accessible.name: text; onClicked: dialog.save() }
        }
    }
}
