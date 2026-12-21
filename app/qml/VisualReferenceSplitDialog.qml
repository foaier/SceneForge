import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

Dialog {
    id: root
    required property var controller
    property string referenceId: ""
    property var shotOptions: []

    objectName: "visualReferenceSplitDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, parent.width - 32)
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("为单个镜头拆分视觉参考")

    function openForReference(id) {
        const snapshot = controller.visualReferenceSnapshot(id)
        const reference = snapshot.reference || ({})
        if (!snapshot.projectId || !reference.id) return false
        referenceId = id
        shotOptions = controller.shots.filter(function(shot) {
            return reference.shotIds.indexOf(shot.id) >= 0
        }).map(function(shot) {
            return { id: shot.id, title: qsTr("镜头 %1 · %2").arg(shot.sortOrder + 1).arg(shot.title) }
        })
        if (shotOptions.length === 0) return false
        shotSelection.currentIndex = 0
        open()
        return true
    }

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: qsTr("拆分会把所选镜头移到一条独立视觉参考中，并复制当前图片候选、用途说明和设定关联。图片文件继续共用；拆分后，两条参考的候选与采用状态分别维护。")
            wrapMode: Text.Wrap
        }
        ComboBox {
            id: shotSelection
            objectName: "visualReferenceSplitShotSelection"
            Layout.fillWidth: true
            model: root.shotOptions
            textRole: "title"
            valueRole: "id"
            Accessible.name: qsTr("选择要拆分的镜头")
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            Button { text: qsTr("取消"); onClicked: root.reject() }
            Button {
                objectName: "confirmVisualReferenceSplit"
                text: qsTr("拆分为独立参考")
                enabled: shotSelection.currentValue !== undefined
                onClicked: {
                    if (root.controller.splitVisualReferenceForShot(root.referenceId, shotSelection.currentValue))
                        root.accept()
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: root.controller.errorMessage
            color: Theme.error
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
        }
    }
}
