import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: dialog
    objectName: "importSourceRecoveryDialog"
    required property var projects
    property string targetProjectId: ""
    property string importId: ""
    property string sourceName: ""
    property url sourceFile
    property string errorText: ""
    property var returnFocusItem: null
    readonly property var hostWindow: contentItem.Window.window
    title: qsTr("重新提供导入原件")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(700, parent.width - 32)
    height: Math.min(480, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function openFor(record, returnItem) {
        targetProjectId = projects.currentProjectId
        importId = record.id
        sourceName = record.sourceName
        returnFocusItem = returnItem || null
        open()
    }
    function restoreFocus() {
        if (!opened) return
        hostWindow.requestActivate()
        if (restoreButton.enabled) restoreButton.forceActiveFocus(Qt.PopupFocusReason)
        else chooseButton.forceActiveFocus(Qt.PopupFocusReason)
    }
    onOpened: {
        sourceFile = ""
        errorText = ""
        chooseButton.forceActiveFocus(Qt.PopupFocusReason)
    }
    onClosed: {
        if (returnFocusItem) returnFocusItem.forceActiveFocus(Qt.PopupFocusReason)
    }
    onSourceFileChanged: errorText = ""

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: qsTr("导入记录：") + dialog.sourceName
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("选择与最初导入时内容完全一致的文件，核验后补回作品内副本。文件名可以不同。剧本、版本及校正记录保持不变；已有的不同内容不会被覆盖。")
            wrapMode: Text.Wrap
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            TextArea {
                objectName: "recoverySelectedFile"
                text: dialog.sourceFile.toString().length ? dialog.sourceFile.toString() : qsTr("尚未选择原件")
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                Accessible.name: qsTr("本次提供的原件位置")
            }
        }
        Label {
            objectName: "recoveryError"
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.errorText
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#F0B58A"
        }
        RowLayout {
            Layout.fillWidth: true
            Button { text: qsTr("取消（Esc）"); onClicked: dialog.close() }
            Item { Layout.fillWidth: true }
            Button {
                id: chooseButton
                objectName: "chooseRecoverySource"
                text: qsTr("选择原件")
                onClicked: sourcePicker.open()
            }
            Button {
                id: restoreButton
                objectName: "confirmSourceRecovery"
                text: qsTr("核验并补回")
                highlighted: true
                enabled: dialog.sourceFile.toString().length > 0
                onClicked: {
                    if (dialog.projects.restoreImportedSource(dialog.targetProjectId, dialog.importId, dialog.sourceFile))
                        dialog.close()
                    else dialog.errorText = dialog.projects.errorMessage
                }
            }
        }
    }
    FileDialog {
        id: sourcePicker
        objectName: "recoverySourcePicker"
        title: qsTr("选择与导入时内容一致的原件")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("剧本文档 (*.docx *.pdf *.fountain)"), qsTr("所有文件 (*)")]
        onAccepted: {
            dialog.sourceFile = selectedFile
            Qt.callLater(dialog.restoreFocus)
        }
        onRejected: Qt.callLater(dialog.restoreFocus)
    }
}
