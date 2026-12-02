import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "duplicateProjectDialog"
    required property var projects
    property string selectedProjectPath: ""
    readonly property bool running: projects.projectDuplicateBusy
    readonly property var task: projects.projectDuplicateStatus
    title: running ? qsTr("正在复制作品") : qsTr("复制作品")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(620, parent.width - 32)
    height: Math.min(370, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function showProject(path) {
        if (projects.startProjectDuplicate(path)) {
            selectedProjectPath = path
            open()
        }
    }
    function dismiss() {
        if (running) projects.cancelProjectDuplicate()
        else close()
    }
    onAboutToHide: projects.cancelProjectDuplicate()
    onOpened: cancelButton.forceActiveFocus(Qt.PopupFocusReason)
    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible
        onActivated: dialog.dismiss()
    }
    Connections {
        target: dialog.projects
        function onProjectDuplicateChanged() {
            if (!dialog.projects.projectDuplicateBusy
                    && dialog.projects.projectDuplicateStatus.state === "completed") dialog.close()
        }
    }
    contentItem: ScrollView {
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 14
            Keys.onEscapePressed: function(event) { dialog.dismiss(); event.accepted = true }
            Label {
                Layout.fillWidth: true
                text: qsTr("将创建独立副本，包含剧本、设定、版本、媒体和其他持久文件。源作品会保留，缓存和临时文件不复制。")
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                objectName: "duplicateTaskPhase"
                text: dialog.task.phase || ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            ProgressBar {
                objectName: "duplicateProgress"
                Layout.fillWidth: true
                visible: dialog.running
                from: 0
                to: 100
                value: Math.max(0, dialog.task.percent || 0)
                indeterminate: dialog.task.percent < 0
                Accessible.name: qsTr("作品复制进度")
            }
            Label {
                Layout.fillWidth: true
                visible: dialog.running
                text: dialog.task.canCancel ? qsTr("可取消复制；取消后清理临时文件。")
                    : dialog.task.state === "cancelling" ? qsTr("正在等待当前操作结束并清理，请稍候。")
                    : qsTr("正在完成副本，暂不可取消，请等待结果。")
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                visible: !!dialog.task.error
                text: dialog.task.error || ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
        }
    }
    footer: RowLayout {
        spacing: 12
        Item { Layout.fillWidth: true }
        Button {
            objectName: "retryProjectDuplicate"
            text: qsTr("重新复制")
            visible: !dialog.running && (dialog.task.state === "cancelled" || dialog.task.state === "failed")
            onClicked: dialog.projects.startProjectDuplicate(dialog.selectedProjectPath)
            Keys.onEscapePressed: dialog.dismiss()
        }
        Button {
            id: cancelButton
            objectName: "cancelProjectDuplicate"
            text: dialog.running ? qsTr("取消复制") : qsTr("关闭")
            enabled: !dialog.running || !!dialog.task.canCancel
            onClicked: dialog.dismiss()
            Keys.onEscapePressed: dialog.dismiss()
        }
    }
}
