import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    required property var controller
    property var preview: ({})
    property var titles: []
    objectName: "sceneExtractionDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(700, parent.width - 32)
    height: Math.min(540, parent.height - 32)
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("从未关联剧本建立场次候选")
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showPreview() {
        preview = controller.unassignedSceneExtractionPreview()
        titles = (preview.groups || []).map(g => g.title)
        confirmed.checked = false
        controller.clearError()
        open()
    }
    contentItem: ColumnLayout {
        Label {
            Layout.fillWidth: true
            text: qsTr("仅整理尚未关联场次的段落；按明确的场景标题分组，无标题内容保留为待核对场次。已有场次与正文不重写。确认后逐场打开“场次信息”校正地点、时间、角色和道具；未知项留空。")
            wrapMode: Text.Wrap
        }
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: scroll.availableWidth
                Label { visible: !root.titles.length; text: qsTr("没有未关联场次的段落。") }
                Repeater {
                    model: root.preview.groups || []
                    delegate: ColumnLayout {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        TextField {
                            Layout.fillWidth: true
                            text: root.titles[index] || ""
                            Accessible.name: qsTr("候选场次标题 %1").arg(index + 1)
                            onTextEdited: { let next = root.titles.slice(); next[index] = text; root.titles = next; confirmed.checked = false }
                        }
                        TextArea {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 100
                            text: modelData.source
                            readOnly: true
                            textFormat: TextEdit.PlainText
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                        }
                    }
                }
            }
        }
        CheckBox { id: confirmed; objectName: "sceneExtractionConfirmed"; text: qsTr("已核对分组及来源，建立待核对场次"); enabled: root.titles.length > 0 }
        Label { Layout.fillWidth: true; text: root.controller.errorMessage; color: "#E48A82"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
    }
    footer: DialogButtonBox {
        Button { text: qsTr("取消"); onClicked: root.close() }
        Button {
            objectName: "applySceneExtraction"
            text: qsTr("确认建立场次")
            enabled: confirmed.checked && root.titles.length > 0
            onClicked: if (root.controller.applyUnassignedSceneExtraction(root.preview, root.titles)) root.close()
        }
    }
}
