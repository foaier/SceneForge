import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: dialog
    objectName: "removeProjectDialog"
    required property var projects
    property string selectedProjectPath: ""
    readonly property var preview: projects.projectRemovalPreview
    readonly property bool inspecting: projects.removalPreviewBusy
    readonly property bool removing: projects.projectRemovalBusy
    property bool removalSubmitted: false
    property bool showRemovalResult: false
    readonly property bool running: inspecting || projects.removalBackupBusy || removing
    readonly property var task: removing ? projects.projectRemovalStatus
        : inspecting ? projects.removalPreviewStatus : projects.removalBackupStatus
    title: inspecting ? qsTr("正在检查移除范围")
        : removing ? qsTr("正在移到系统回收站")
        : projects.removalBackupBusy ? qsTr("正在创建移除前备份") : qsTr("移到系统回收站")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(700, parent.width - 32)
    height: Math.min(540, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function startBackup(destination) {
        showRemovalResult = false
        acknowledged.checked = false
        projects.startRemovalBackup(destination)
    }
    function showProject(path) {
        if (projects.startRemovalPreview(path)) {
            selectedProjectPath = path
            open()
        }
    }
    function recheck() {
        showRemovalResult = false
        acknowledged.checked = false
        projects.startRemovalPreview(selectedProjectPath)
    }
    function dismiss() {
        if (removing) projects.cancelProjectRemovalTask()
        else if (inspecting) projects.cancelRemovalPreview()
        else if (projects.removalBackupBusy) projects.cancelRemovalBackup()
        else close()
    }
    function restoreFocus() {
        if (!opened) return
        contentItem.Window.window.requestActivate()
        if (running || !preview.id) cancelButton.forceActiveFocus(Qt.PopupFocusReason)
        else backupButton.forceActiveFocus(Qt.PopupFocusReason)
    }
    onPreviewChanged: acknowledged.checked = false
    onOpened: {
        if (!running) showRemovalResult = false
        if (preview.path) selectedProjectPath = preview.path
        acknowledged.checked = false
        cancelButton.forceActiveFocus(Qt.PopupFocusReason)
    }
    onAboutToHide: { projects.cancelProjectRemoval(); selectedProjectPath = "" }
    Connections {
        target: dialog.projects
        function onRemovalBackupChanged() {
            if (!dialog.opened) return
            acknowledged.checked = false
            cancelButton.forceActiveFocus(Qt.PopupFocusReason)
        }
        function onRemovalPreviewChanged() {
            if (!dialog.opened) return
            acknowledged.checked = false
            cancelButton.forceActiveFocus(Qt.PopupFocusReason)
        }
        function onProjectRemovalChanged() {
            if (!dialog.opened) return
            acknowledged.checked = false
            if (dialog.projects.projectRemovalBusy) cancelButton.forceActiveFocus(Qt.PopupFocusReason)
            else if (dialog.removalSubmitted) {
                dialog.removalSubmitted = false
                if (dialog.projects.projectRemovalStatus.state === "completed") dialog.close()
                else cancelButton.forceActiveFocus(Qt.PopupFocusReason)
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 12
        Keys.onEscapePressed: event => { dialog.dismiss(); event.accepted = true }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                spacing: 12
                Label {
                    Layout.fillWidth: true
                    text: dialog.preview.id
                        ? qsTr("将作品“%1”及其全部本地文件移到系统回收站。共 %2 个文件（含 %3 个素材文件），约 %4 MiB。")
                            .arg(dialog.preview.name).arg(dialog.preview.fileCount).arg(dialog.preview.mediaCount)
                            .arg(((dialog.preview.totalBytes || 0) / 1048576).toFixed(2))
                        : dialog.removing ? qsTr("正在复核并移除已确认的作品：%1").arg(dialog.selectedProjectPath)
                        : dialog.inspecting ? qsTr("正在检查所选作品的文件和数据库。检查完成后才能核对并确认移除。")
                        : qsTr("尚无有效的移除范围，请重新检查后再决定。")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("可先备份数据库、媒体和其他持久文件；缓存与临时文件不纳入备份。备份成功后不会自动移除作品。")
                    wrapMode: Text.Wrap
                }
                Label {
                    objectName: "removalPrivacyNotice"
                    Layout.fillWidth: true; visible: !!dialog.preview.id; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("外部服务本地记录：%1 条。%2").arg(dialog.preview.externalSendRecordCount || 0).arg(dialog.preview.privacyNotice || "")
                }
                Repeater {
                    model: dialog.preview.externalSendRecords || []
                    Label {
                        required property var modelData
                        Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText
                        text: qsTr("%1 · %2 · %3 · %4\n服务端删除渠道：%5；限制：%6")
                            .arg(modelData.service).arg(modelData.purpose).arg(modelData.target).arg(modelData.time)
                            .arg(modelData.deletionChannel || qsTr("未知")).arg(modelData.deletionLimits || qsTr("未知"))
                    }
                }
                Label {
                    objectName: "removalTaskPhase"
                    Layout.fillWidth: true
                    visible: dialog.running
                    text: dialog.task.phase || ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                ProgressBar {
                    objectName: "removalBackupProgress"
                    Layout.fillWidth: true
                    visible: dialog.running
                    from: 0
                    to: 100
                    value: Math.max(0, dialog.task.percent || 0)
                    indeterminate: (!dialog.inspecting && !dialog.removing) || dialog.task.percent < 0
                    Accessible.name: dialog.removing ? qsTr("作品移除进度")
                        : dialog.inspecting ? qsTr("移除范围检查进度") : qsTr("移除前备份正在执行当前步骤")
                }
                Label {
                    Layout.fillWidth: true
                    visible: dialog.running
                    text: dialog.removing
                        ? (dialog.task.state === "cancelling" ? qsTr("正在等待范围复核结束，尚未调用系统回收站。")
                            : dialog.task.canCancel ? qsTr("正在复核已确认的范围，此时可取消移除。")
                            : qsTr("已进入系统回收站操作，暂不可取消。请等待系统返回实际结果。"))
                        : dialog.inspecting
                        ? (dialog.task.state === "cancelling" ? qsTr("正在等待当前检查结束，取消后可重新检查。")
                            : qsTr("文件和数据库在后台检查；可随时取消，检查完成不会自动移除作品。"))
                        : dialog.task.state === "cancelling"
                        ? qsTr("正在等待当前操作结束并清理临时文件，原作品保持不变。")
                        : qsTr("按阶段显示进度。最后发布开始前可取消，发布开始后以实际结果为准。")
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: !dialog.running && dialog.showRemovalResult && dialog.projects.projectRemovalStatus.state === "cancelled"
                    text: qsTr("移除已取消，尚未调用系统回收站。重新检查范围后才能再次确认移除。")
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: !dialog.running && !dialog.preview.id && dialog.projects.removalPreviewStatus.state === "cancelled"
                    text: qsTr("检查已取消，作品尚未移除。可重新检查，或关闭此窗口。")
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: dialog.projects.errorMessage.length > 0
                    text: dialog.projects.errorMessage
                    textFormat: Text.PlainText
                    color: "#F0C4C1"
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: !dialog.running && !!dialog.preview.backupNeedsReview
                    text: qsTr("备份尚未完成，原作品已保留。请重试备份，或重新检查范围后决定是否移除。")
                    wrapMode: Text.Wrap
                }
                Label {
                    objectName: "removalBackupResult"
                    Layout.fillWidth: true
                    visible: !!dialog.preview.backupPath
                    text: qsTr("已创建移除前资料包：%1\n原作品仍保留，请再次核对后决定是否移除。")
                        .arg(dialog.preview.backupPath || "")
                    textFormat: Text.PlainText
                    color: "#B9D4BF"
                    wrapMode: Text.WrapAnywhere
                }
                Button {
                    objectName: "recheckRemovalRange"
                    text: qsTr("重新检查范围")
                    visible: !dialog.running
                    enabled: dialog.selectedProjectPath.length > 0
                    onClicked: dialog.recheck()
                }
                Button {
                    id: backupButton
                    objectName: "backupBeforeRemoval"
                    text: qsTr("先创建移除前资料包")
                    visible: !dialog.running
                    enabled: !!dialog.preview.id
                    onClicked: folder.open()
                }
            }
        }
        CheckBox {
            id: acknowledged
            objectName: "removalAcknowledgement"
            text: qsTr("已核对作品与移除范围，确认移到系统回收站")
            enabled: !dialog.running && !!dialog.preview.id && !dialog.preview.backupNeedsReview
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                id: cancelButton
                objectName: "cancelRemovalBackup"
                text: dialog.inspecting ? qsTr("取消检查（Esc）")
                    : dialog.removing ? qsTr("取消移除（Esc）")
                    : dialog.running ? qsTr("取消备份（Esc）") : qsTr("取消移除（Esc）")
                enabled: !dialog.running || !!dialog.task.canCancel
                onClicked: dialog.dismiss()
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "confirmProjectRemoval"
                text: qsTr("移到系统回收站")
                enabled: acknowledged.enabled && acknowledged.checked
                onClicked: {
                    dialog.showRemovalResult = true
                    dialog.removalSubmitted = dialog.projects.startProjectRemoval()
                }
            }
        }
    }
    FolderDialog {
        id: folder
        objectName: "removalBackupFolder"
        title: qsTr("选择移除前资料包的保存位置")
        onAccepted: { dialog.startBackup(selectedFolder); Qt.callLater(dialog.restoreFocus) }
        onRejected: Qt.callLater(dialog.restoreFocus)
    }
}
