import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    required property var reviewModel
    property var preview: ({})
    property var selectedRows: []
    property string errorMessage: ""
    signal suggestionsApplied()
    objectName: "importStructureDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(720, parent.width - 32)
    height: Math.min(530, parent.height - 32)
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("识别结构 · 核对后采用")
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function inspect() {
        preview = reviewModel.structureSuggestions()
        selectedRows = []
        errorMessage = ""
        choices.currentIndex = 0
    }
    function showSuggestions() { inspect(); open(); choices.forceActiveFocus() }
    function typeName(type) {
        return ({ scene_heading: qsTr("场景标题"), character: qsTr("角色名"), dialogue: qsTr("对白"),
            transition: qsTr("转场"), narration: qsTr("旁白"), voice_over: qsTr("画外音"),
            sound_effect: qsTr("音效"), music: qsTr("音乐"), action: qsTr("动作") })[type] || type
    }
    function toggle(row) {
        selectedRows = selectedRows.indexOf(row) >= 0 ? selectedRows.filter(r => r !== row) : selectedRows.concat([row])
    }
    contentItem: ColumnLayout {
        Label {
            Layout.fillWidth: true
            text: qsTr("只建议未核对的自由文本。勾选要采用的项；文字类型和角色判断可能有误，原文保持不变。采用后仍需完成导入核对。")
            wrapMode: Text.Wrap
        }
        Label {
            visible: choices.count === 0
            Layout.fillWidth: true
            text: qsTr("没有可明确建议的结构。请回到校正窗口手工选择类型，或拆分多行段落后重试。")
            wrapMode: Text.Wrap
        }
        ListView {
            id: choices
            objectName: "importStructureChoices"
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: root.preview.suggestions || []
            clip: true
            spacing: 8
            activeFocusOnTab: true
            Accessible.role: Accessible.List
            Accessible.name: qsTr("结构识别候选")
            Accessible.description: qsTr("上下方向键选择，空格勾选或取消采用。")
            Keys.onSpacePressed: if (currentIndex >= 0 && currentIndex < count) root.toggle(model[currentIndex].row)
            delegate: ItemDelegate {
                id: rowControl
                required property var modelData
                required property int index
                width: ListView.view.width
                highlighted: ListView.isCurrentItem
                Accessible.role: Accessible.CheckBox
                Accessible.name: modelData.location + "，" + modelData.reason
                Accessible.checkable: true
                Accessible.checked: root.selectedRows.indexOf(modelData.row) >= 0
                Accessible.onToggleAction: root.toggle(modelData.row)
                onClicked: { choices.currentIndex = index; root.toggle(modelData.row); choices.forceActiveFocus() }
                contentItem: ColumnLayout {
                    Label {
                        Layout.fillWidth: true
                        text: (root.selectedRows.indexOf(rowControl.modelData.row) >= 0 ? qsTr("已选 · ") : qsTr("未选择 · ")) + rowControl.modelData.location
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                    Label { Layout.fillWidth: true; text: rowControl.modelData.original; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                    Label {
                        Layout.fillWidth: true
                        text: rowControl.modelData.parts.map(p => root.typeName(p.type) + "：" + p.text).join("\n")
                        color: "#E7BE7A"; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    }
                    Label { Layout.fillWidth: true; text: rowControl.modelData.reason; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#B8BDC5" }
                }
                background: Rectangle {
                    color: rowControl.highlighted ? "#3C3429" : "#222428"
                    border.color: rowControl.highlighted && choices.activeFocus ? "#A4C8FF" : "#3A3D42"
                    border.width: rowControl.highlighted && choices.activeFocus ? 2 : 1
                    radius: 3
                }
            }
        }
        Label { Layout.fillWidth: true; text: root.errorMessage; color: "#E48A82"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
        RowLayout {
            Button { text: qsTr("重新识别"); onClicked: root.inspect() }
            Button { text: qsTr("取消"); onClicked: root.close() }
            Button {
                objectName: "applyImportStructure"
                text: qsTr("采用选中建议（%1）").arg(root.selectedRows.length)
                enabled: root.selectedRows.length > 0
                onClicked: {
                    if (root.reviewModel.applyStructureSuggestions(root.preview, root.selectedRows)) {
                        root.suggestionsApplied()
                        root.close()
                    } else root.errorMessage = qsTr("校正内容已变化、选择无效或拆分后超过 5000 段。请重新识别并核对，或减少选择；本次未采用任何建议。")
                }
            }
        }
    }
}
