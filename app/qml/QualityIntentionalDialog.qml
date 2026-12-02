import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "qualityIntentionalDialog"
    required property var projects
    property var baseline: ({})
    property string projectId: ""
    property string localError: ""
    title: qsTr("记录有意变化")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(640, parent.width - 32)
    height: Math.min(480, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.placeholderText: "#9EA2AA"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function showFinding(finding) {
        baseline = JSON.parse(JSON.stringify(finding))
        projectId = projects.currentProjectId
        reason.text = baseline.reviewReason || ""
        localError = ""
        open()
    }
    function apply() {
        if (reason.text.trim() === "") {
            localError = qsTr("请说明为什么保留当前设计。")
            reason.forceActiveFocus(Qt.OtherFocusReason)
            return
        }
        if (projects.setQualityFindingIntentional(projectId, baseline, reason.text)) close()
        else localError = projects.errorMessage
    }
    onOpened: reason.forceActiveFocus(Qt.PopupFocusReason)
    onClosed: { baseline = ({}); projectId = ""; reason.text = ""; localError = "" }
    Shortcut { sequence: "Escape"; enabled: dialog.visible; onActivated: dialog.close() }
    contentItem: ColumnLayout {
        spacing: 10
        Label {
            Layout.fillWidth: true
            text: (dialog.baseline.location || "") + " · " + (dialog.baseline.title || "")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("说明这是有意的创作安排。确认后保存理由；镜头和剧本保持当前内容。")
            wrapMode: Text.Wrap
            color: "#A5A8AE"
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            TextArea {
                id: reason
                objectName: "qualityIntentionalReason"
                placeholderText: qsTr("例如：这一镜头刻意保持静止，突出人物等待时的压迫感。")
                Accessible.name: qsTr("保留当前设计的理由")
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                onTextChanged: dialog.localError = ""
                // 优先处理焦点导航，避免多行输入框把 Tab 写入理由。
                KeyNavigation.priority: KeyNavigation.BeforeItem
                KeyNavigation.tab: saveButton
                KeyNavigation.backtab: cancelButton
            }
        }
        Label {
            objectName: "qualityIntentionalError"
            Layout.fillWidth: true
            visible: dialog.localError !== ""
            text: dialog.localError
            color: "#EE9A9A"
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            Button {
                id: cancelButton
                objectName: "cancelQualityIntentional"
                text: qsTr("取消")
                onClicked: dialog.close()
                KeyNavigation.tab: reason
            }
            Button {
                id: saveButton
                objectName: "saveQualityIntentional"
                text: qsTr("确认有意变化")
                highlighted: true
                onClicked: dialog.apply()
                KeyNavigation.tab: cancelButton
            }
        }
    }
}
