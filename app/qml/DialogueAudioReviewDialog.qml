import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "dialogueAudioReviewDialog"
    required property var projects
    property var report: ({})
    signal inspectLine(string lineId)
    title: qsTr("按语言检查对白录音")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(760, parent.width - 32); height: Math.min(680, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function showReview() {
        report = ({})
        var choices = []
        for (var line of projects.dialogueLines)
            if (!choices.some(item => item.toLowerCase() === line.language.toLowerCase())) choices.push(line.language)
        language.model = choices; language.currentIndex = choices.length ? 0 : -1
        open()
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { dialog.report = ({}) }
        function onEpisodeChanged() { dialog.report = ({}); if (dialog.visible) dialog.close() }
        function onProjectChanged() { dialog.report = ({}); if (dialog.visible) dialog.close() }
    }
    DialogueMediaBatchDialog {
        id: mediaBatch; projects: dialog.projects; checker: dialogueMediaBatchController
        onInspectLine: function(lineId) { dialog.close(); dialog.inspectLine(lineId) }
    }
    contentItem: ColumnLayout {
        RowLayout {
            ComboBox { id: language; objectName: "audioReviewLanguage"; Layout.fillWidth: true; Accessible.name: qsTr("检查对白语言"); onActivated: dialog.report = ({}) }
            Button { objectName: "runDialogueAudioReview"; text: qsTr("检查当前状态"); enabled: language.currentIndex >= 0; onClicked: dialog.report = dialog.projects.dialogueAudioReview(language.currentText) }
        }
        Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            text: dialog.report.lineCount !== undefined ? qsTr("本语言 %1 句，已采用录音 %2 句，%3 条提示；其中 %4 句已保存媒体关联且当前登记内容一致。下方未检查事项仍需完成。")
                .arg(dialog.report.lineCount).arg(dialog.report.acceptedCount).arg(dialog.report.findings.length).arg(dialog.report.linkedCount)
                : qsTr("选择语言后检查。内容变更会清除旧报告；外部文件变化后请重新检查。")
        }
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth
                Repeater {
                    model: dialog.report.findings || []
                    delegate: Frame {
                        required property var modelData
                        Layout.fillWidth: true
                        ColumnLayout {
                            anchors.fill: parent
                            Label { Layout.fillWidth: true; text: modelData.title; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#D8B575" }
                            Label { Layout.fillWidth: true; text: modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                            Label { Layout.fillWidth: true; text: modelData.detail; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#A5A8AE" }
                            Button { text: qsTr("查看本句录音"); onClicked: { dialog.close(); dialog.inspectLine(modelData.lineId) } }
                        }
                    }
                }
                Repeater {
                    model: dialog.report.pendingChecks || []
                    delegate: Label {
                        required property var modelData
                        Layout.fillWidth: true; text: qsTr("未完成检查 · ") + modelData.title + "\n" + modelData.detail
                        wrapMode: Text.Wrap; textFormat: Text.PlainText; padding: 8; color: "#A5A8AE"
                    }
                }
            }
        }
        Button {
            objectName: "openDialogueMediaBatch"; text: qsTr("检查整集录音与媒体…"); Accessible.name: text
            enabled: language.currentIndex >= 0 && !dialogueMediaBatchController.busy
            onClicked: mediaBatch.showBatch(language.currentText)
        }
        Button { text: qsTr("关闭"); Layout.alignment: Qt.AlignRight; onClicked: dialog.close() }
    }
}
