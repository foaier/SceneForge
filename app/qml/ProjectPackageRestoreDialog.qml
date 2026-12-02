import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: dialog
    objectName: "packageRestoreDialog"
    required property var projects
    property url sourceDirectory
    property url destination
    readonly property var preview: projects.packageRestorePreview
    readonly property bool hasPreview: !!preview.targetPath
    readonly property bool inspecting: projects.packageRestorePreviewBusy
    readonly property bool running: inspecting || projects.packageRestoreBusy
    property string taskKind: ""
    readonly property var task: taskKind === "preview" ? projects.packageRestorePreviewStatus
        : taskKind === "restore" ? projects.packageRestoreStatus : ({})
    property bool submitted: false
    readonly property var hostWindow: contentItem.Window.window
    title: inspecting ? qsTr("正在检查恢复范围")
        : running ? qsTr("正在恢复资料包") : hasPreview ? qsTr("确认恢复范围与位置") : qsTr("恢复资料包")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(860, parent.width - 32)
    height: Math.min(700, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function invalidate() {
        if (acknowledged) acknowledged.checked = false
        if (projects) projects.cancelPackageRestorePreview()
    }
    function prepare() {
        acknowledged.checked = false
        if (projects.startPackageRestorePreview(sourceDirectory, destination, copyName.text)) {
            taskKind = "preview"
            cancelButton.forceActiveFocus(Qt.TabFocusReason)
        }
    }
    function dismiss() {
        if (inspecting) projects.cancelPackageRestorePreview()
        else if (projects.packageRestoreBusy) projects.cancelPackageRestore()
        else close()
    }
    function restoreFocus() {
        if (!opened) return
        hostWindow.requestActivate()
        if (running) cancelButton.forceActiveFocus(Qt.PopupFocusReason)
        else if (hasPreview) previewText.forceActiveFocus(Qt.PopupFocusReason)
        else chooseSource.forceActiveFocus(Qt.PopupFocusReason)
    }
    onSourceDirectoryChanged: invalidate()
    onDestinationChanged: invalidate()
    onPreviewChanged: acknowledged.checked = false
    onOpened: {
        if (running) { cancelButton.forceActiveFocus(Qt.PopupFocusReason); return }
        taskKind = ""
        submitted = false
        invalidate()
        projects.clearError()
        sourceDirectory = ""
        destination = projects.libraryRoot.length ? "file:///" + projects.libraryRoot.replace(/\\/g, "/") : ""
        copyName.text = ""
        chooseSource.forceActiveFocus(Qt.PopupFocusReason)
    }
    onAboutToHide: { if (projects.packageRestoreBusy) projects.cancelPackageRestore(); invalidate() }
    Connections {
        target: dialog.projects
        function onPackageRestoreChanged() {
            if (!dialog.opened) return
            if (dialog.projects.packageRestoreBusy) cancelButton.forceActiveFocus(Qt.PopupFocusReason)
            else if (dialog.submitted) {
                dialog.submitted = false
                if (dialog.projects.packageRestoreStatus.state === "completed") dialog.close()
                else chooseSource.forceActiveFocus(Qt.PopupFocusReason)
            }
        }
        function onPackageRestorePreviewTaskChanged() {
            if (!dialog.opened) return
            acknowledged.checked = false
            if (dialog.projects.packageRestorePreviewBusy) cancelButton.forceActiveFocus(Qt.PopupFocusReason)
            else Qt.callLater(function() {
                if (!dialog.opened || dialog.running) return
                if (dialog.hasPreview) previewText.forceActiveFocus(Qt.TabFocusReason)
                else chooseSource.forceActiveFocus(Qt.TabFocusReason)
            })
        }
    }

    contentItem: ColumnLayout {
        spacing: 10
        Keys.onEscapePressed: event => { dialog.dismiss(); event.accepted = true }
        Label {
            Layout.fillWidth: true
            text: qsTr("先核对资料包内容和保存位置，确认后创建独立副本。成功后切换到目标资料库并显示作品列表。")
            wrapMode: Text.Wrap
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: dialog.running ? 2 : dialog.hasPreview ? 1 : 0
            ScrollView {
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width
                    spacing: 12
                    Label { text: qsTr("资料包目录") }
                    Label {
                        Layout.fillWidth: true
                        text: dialog.sourceDirectory.toString() || qsTr("尚未选择")
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                    }
                    Button {
                        id: chooseSource
                        objectName: "chooseRestoreSource"
                        text: qsTr("选择资料包")
                        onClicked: sourceFolder.open()
                    }
                    Label { text: qsTr("目标资料库") }
                    Label {
                        Layout.fillWidth: true
                        text: dialog.destination.toString() || qsTr("尚未选择")
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                    }
                    Button {
                        objectName: "chooseRestoreDestination"
                        text: qsTr("选择恢复位置")
                        onClicked: { destinationFolder.currentFolder = dialog.destination; destinationFolder.open() }
                    }
                    Label { text: qsTr("副本名称（留空使用原名称＋恢复副本）") }
                    TextField {
                        id: copyName
                        objectName: "restoreCopyName"
                        Layout.fillWidth: true
                        selectByMouse: true
                        Accessible.name: qsTr("恢复副本名称")
                        onTextChanged: dialog.invalidate()
                    }
                }
            }
            ScrollView {
                clip: true
                TextArea {
                    id: previewText
                    objectName: "restorePreviewText"
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    text: dialog.hasPreview ? qsTr("原作品：") + dialog.preview.sourceName
                        + "\n" + qsTr("资料包：") + dialog.preview.packagePath
                        + "\n\n" + qsTr("副本名称：") + dialog.preview.projectName
                        + "\n" + qsTr("保存位置：") + dialog.preview.targetPath
                        + "\n\n" + qsTr("清单中的文件：%1 个，%2 MiB（不含恢复时产生的额外空间）")
                            .arg(dialog.preview.fileCount).arg((dialog.preview.totalBytes / 1048576).toFixed(2))
                        + "\n\n" + qsTr("纳入范围：") + ((dialog.preview.included || []).join("、") || qsTr("无可选内容"))
                        + "\n" + qsTr("未纳入：") + ((dialog.preview.omitted || []).join("、") || qsTr("无"))
                        + ((dialog.preview.warnings || []).length ? "\n\n" + dialog.preview.warnings.join("\n") : "")
                        + "\n\n" + qsTr("以上按资料包清单展示。确认后校验实际文件，全部成功才生成副本；原资料包保持原样。") : ""
                    Accessible.name: qsTr("恢复位置、内容范围与缺失项预览")
                    background: Rectangle {
                        color: "#1E2023"
                        border.color: previewText.activeFocus ? "#A4C8FF" : "#3A3D42"
                    }
                }
            }
            ColumnLayout {
                Item { Layout.fillHeight: true }
                Label {
                    objectName: "restoreTaskPhase"
                    Layout.fillWidth: true
                    text: dialog.task.phase || ""
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.name: text
                }
                ProgressBar {
                    objectName: "restoreTaskProgress"
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    value: dialog.task.percent || 0
                    indeterminate: dialog.task.percent < 0 || dialog.task.state === "cancelling"
                    Accessible.name: dialog.inspecting ? qsTr("恢复预览检查进度") : qsTr("当前恢复步骤的进度")
                }
                Label {
                    Layout.fillWidth: true
                    text: dialog.inspecting
                        ? (dialog.task.state === "cancelling" ? qsTr("正在等待当前清单检查结束，未创建副本。")
                            : qsTr("正在读取并校验资料包清单，可取消。检查完成后仍需核对范围并确认。"))
                        : dialog.task.state === "cancelling"
                        ? qsTr("已收到取消请求，等待当前检查结束并清理临时副本。")
                        : qsTr("进度按校验、复制和复核步骤分别显示。请等待完成；取消会清理本次临时副本。")
                    wrapMode: Text.Wrap
                }
                Item { Layout.fillHeight: true }
            }
        }
        Label {
            Layout.fillWidth: true
            text: dialog.projects.errorMessage
            textFormat: Text.PlainText
            visible: text.length > 0
            color: "#F0B58A"
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            visible: !dialog.running && !dialog.hasPreview && dialog.task.state === "cancelled"
            text: dialog.taskKind === "preview" ? qsTr("预览检查已取消，未创建副本。可重新预览后再确认。")
                : qsTr("恢复已取消，临时副本已清理。可重新预览后再恢复。")
            wrapMode: Text.Wrap
        }
        CheckBox {
            id: acknowledged
            objectName: "restoreAcknowledgement"
            text: qsTr("已核对恢复位置、纳入范围与缺失项")
            visible: dialog.hasPreview
            enabled: dialog.hasPreview && !dialog.running
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                id: cancelButton
                objectName: "cancelPackageRestore"
                text: dialog.inspecting ? qsTr("取消检查（Esc）")
                    : dialog.running ? qsTr("取消恢复（Esc）") : qsTr("关闭（Esc）")
                enabled: !dialog.running || !!dialog.task.canCancel
                onClicked: dialog.dismiss()
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "editRestoreOptions"
                text: qsTr("修改位置或名称")
                visible: dialog.hasPreview
                onClicked: { dialog.invalidate(); copyName.forceActiveFocus(Qt.TabFocusReason) }
            }
            Button {
                objectName: "prepareRestorePreview"
                text: qsTr("预览恢复范围")
                visible: !dialog.hasPreview && !dialog.running
                enabled: dialog.sourceDirectory.toString().length > 0 && dialog.destination.toString().length > 0
                onClicked: dialog.prepare()
            }
            Button {
                objectName: "confirmPackageRestore"
                text: qsTr("确认恢复副本")
                highlighted: true
                visible: dialog.hasPreview
                enabled: dialog.hasPreview && !dialog.running && acknowledged.checked
                onClicked: {
                    dialog.taskKind = "restore"
                    dialog.submitted = dialog.projects.startPackageRestore()
                    if (!dialog.submitted) chooseSource.forceActiveFocus(Qt.TabFocusReason)
                }
            }
        }
    }
    FolderDialog {
        id: sourceFolder
        objectName: "restoreSourceFolderDialog"
        title: qsTr("选择要恢复的资料包目录")
        onAccepted: { dialog.sourceDirectory = selectedFolder; Qt.callLater(dialog.restoreFocus) }
        onRejected: Qt.callLater(dialog.restoreFocus)
    }
    FolderDialog {
        id: destinationFolder
        objectName: "restoreDestinationFolderDialog"
        title: qsTr("选择恢复副本的资料库目录")
        onAccepted: { dialog.destination = selectedFolder; Qt.callLater(dialog.restoreFocus) }
        onRejected: Qt.callLater(dialog.restoreFocus)
    }
}
