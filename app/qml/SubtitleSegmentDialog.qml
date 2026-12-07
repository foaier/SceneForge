import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "subtitleSegmentDialog"
    required property var projects
    property var baseline: ({})
    property var segment: ({})
    property string localError: ""
    property bool unsaved: subtitleText.text !== (segment.text || "")
        || startTime.text !== String(segment.startMilliseconds) || endTime.text !== String(segment.endMilliseconds)
    signal inspectLine(string lineId)
    title: qsTr("编辑字幕与对应关系")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(760, parent.width - 32); height: Math.min(690, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18 }
    function showSegment(trackId, segmentId) {
        var snapshot = projects.subtitleTrackSnapshot(trackId)
        if (!snapshot.track) return
        var found = snapshot.track.segments.find(item => item.id === segmentId)
        if (!found) return
        baseline = snapshot; segment = found; localError = ""
        subtitleText.text = found.text; startTime.text = String(found.startMilliseconds); endTime.text = String(found.endMilliseconds)
        confirmation.checked = false
        open(); subtitleText.forceActiveFocus()
    }
    function save() {
        if (!/^[0-9]+$/.test(startTime.text) || !/^[0-9]+$/.test(endTime.text)) { localError = qsTr("起止时间必须为非负整数毫秒。"); return }
        if (projects.saveSubtitleSegment(baseline, segment.id, {text: subtitleText.text, startMilliseconds: Number(startTime.text), endMilliseconds: Number(endTime.text)}, confirmation.checked)) close()
        else localError = projects.errorMessage
    }
    DialoguePreviewDialog { id: picturePreview; objectName: "subtitlePreviewDialog"; projects: dialog.projects; preview: dialoguePreviewController }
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
                    enabled: !dialog.unsaved && !dialoguePreviewController.busy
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
                    KeyNavigation.priority: KeyNavigation.BeforeItem
                    KeyNavigation.tab: startTime
                    Layout.fillWidth: true; Layout.minimumHeight: 90; wrapMode: TextEdit.Wrap; selectByMouse: true
                    onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 8)
                }
                Label { text: qsTr("开始时间（毫秒）") }
                TextField { id: startTime; objectName: "subtitleStart"; Accessible.name: qsTr("字幕开始时间，毫秒"); Layout.fillWidth: true; selectByMouse: true; onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 40) }
                Label { text: qsTr("结束时间（毫秒）") }
                TextField { id: endTime; objectName: "subtitleEnd"; Accessible.name: qsTr("字幕结束时间，毫秒"); Layout.fillWidth: true; selectByMouse: true; onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 40) }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("创建／上次确认时的台词：") + (dialog.segment.sourceSnapshot ? dialog.segment.sourceSnapshot.text || qsTr("未保留") : "")
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("当前表演台词：") + (dialog.segment.currentSource ? dialog.segment.currentSource.text || qsTr("来源不可用") : "")
                }
                Label {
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
                    text: qsTr("已核对本次字幕文字、时间与当前录音的对应关系")
                    Accessible.name: text
                    contentItem: Label { text: confirmation.text; leftPadding: confirmation.indicator.width + 8; wrapMode: Text.Wrap; verticalAlignment: Text.AlignVCenter }
                    onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 80)
                }
                Button { objectName: "listenSubtitleDialogue"; text: qsTr("打开关联对白与录音试听"); Accessible.name: text; onClicked: dialog.inspectLine(dialog.segment.dialogueId); onActiveFocusChanged: if (activeFocus) scroll.contentItem.contentY = Math.max(0, y - 100) }
            }
        }
        Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.localError; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#EF9A9A" }
        RowLayout {
            Button { objectName: "removeSubtitle"; text: qsTr("移除字幕段"); Accessible.name: text; onClicked: removal.open() }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("取消"); Accessible.name: text; onClicked: dialog.close() }
            Button { objectName: "saveSubtitle"; text: qsTr("保存修订"); Accessible.name: text; onClicked: dialog.save() }
        }
    }
}
