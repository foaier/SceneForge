import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "importDraftsDialog"
    required property var importer
    property string discardId: ""
    signal resumed()
    title: qsTr("继续校正导入草稿")
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(680, parent.width - 48)
    height: Math.min(480, parent.height - 48)
    standardButtons: Dialog.Close
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    contentItem: ColumnLayout {
        Label {
            Layout.fillWidth: true
            text: qsTr("这里保留未确认的校正内容。恢复后仍需核对目标，才能写入作品。")
            wrapMode: Text.Wrap
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: dialog.importer.savedDrafts
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                width: list.width
                Label {
                    Layout.fillWidth: true
                    text: modelData.sourceName + " · " + modelData.projectTitle
                    elide: Text.ElideMiddle
                }
                Button {
                    objectName: "resumeImportDraft_" + modelData.id
                    text: qsTr("继续校正")
                    onClicked: {
                        if (dialog.importer.resume(modelData.id)) {
                            dialog.close()
                            dialog.resumed()
                        }
                    }
                }
                Button {
                    objectName: "discardImportDraft_" + modelData.id
                    text: qsTr("放弃")
                    onClicked: { dialog.discardId = modelData.id; discardConfirmation.open() }
                }
            }
        }
        Label {
            visible: dialog.importer.savedDrafts.length === 0
            text: qsTr("当前资料库没有待校正的导入草稿。")
        }
        Label {
            Layout.fillWidth: true
            text: dialog.importer.errorMessage
            color: "#F0B58A"
            wrapMode: Text.Wrap
            visible: text.length > 0
        }
    }
    Dialog {
        id: discardConfirmation
        objectName: "discardImportDraftConfirmation"
        palette: dialog.palette
        title: qsTr("放弃这份导入草稿？")
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 48)
        implicitHeight: 200
        height: Math.min(implicitHeight, parent.height - 48)
        standardButtons: Dialog.Discard | Dialog.Cancel
        contentItem: Label {
            text: qsTr("未确认的校正和分集计划将从草稿列表移除，已有作品和外部原文件保持不变。")
            wrapMode: Text.Wrap
            color: "#ECEDEF"
        }
        background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
        onDiscarded: dialog.importer.discardSavedDraft(dialog.discardId)
    }
}
