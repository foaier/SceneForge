import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    required property var controller
    property var baseline: ({})
    property string operation: ""
    property string targetId: ""
    property var choices: []
    property var preview: ({})
    readonly property bool splitting: operation === "split_scene" || operation === "split_episode"
    objectName: "storyStructureDialog"
    modal: true
    width: Math.min(660, parent.width - 32)
    height: Math.min(480, parent.height - 32)
    anchors.centerIn: parent
    closePolicy: Popup.CloseOnEscape
    title: qsTr("拆分与合并 · 先核对影响范围")
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function showOperation(action, id) {
        baseline = controller.storyStructureSnapshot()
        operation = action
        targetId = id
        preview = ({})
        confirmed.checked = false
        duration.text = ""
        choices = action === "split_episode" ? baseline.scenes.slice(1).map(s => ({ id: s.id, label: s.title }))
            : action === "split_scene" ? baseline.blocks.filter(b => b.sceneId === id).slice(1).map(b => ({ id: b.id, label: b.text.substring(0, 80) || qsTr("空白段落") })) : []
        boundary.currentIndex = choices.length ? 0 : -1
        open()
        if (splitting) boundary.forceActiveFocus()
        else if (operation === "split_shot") duration.forceActiveFocus()
    }
    function boundaryId() { return operation === "split_shot" ? duration.text : boundary.currentIndex >= 0 && boundary.currentIndex < choices.length ? choices[boundary.currentIndex].id : "" }

    contentItem: ScrollView {
        clip: true
        ColumnLayout {
            width: root.availableWidth
            spacing: 12
            Label {
                Layout.fillWidth: true
                text: root.splitting ? qsTr("从以下位置开始移入后半部分：")
                    : root.operation === "copy_shot" ? qsTr("建立独立镜头副本，保留关联依据。")
                    : root.operation === "split_shot" ? qsTr("填写前半镜头的秒数。后半镜头继承设计和关联，稍后可分别调整。")
                    : qsTr("将下一项合入当前项。正式应用前请阅读内容和关联的处理范围。")
                wrapMode: Text.Wrap
            }
            ComboBox {
                id: boundary
                objectName: "structureBoundary"
                Layout.fillWidth: true
                visible: root.splitting
                model: root.choices
                textRole: "label"
                onActivated: { root.preview = ({}); confirmed.checked = false }
            }
            Button {
                objectName: "structurePreview"
                text: qsTr("检查影响范围")
                enabled: !root.splitting || root.choices.length > 0
                onClicked: { root.preview = root.controller.previewStoryStructure(root.baseline, root.operation, root.targetId, root.boundaryId()); confirmed.checked = false }
            }
            TextField {
                id: duration
                objectName: "structureSplitDuration"
                Layout.fillWidth: true
                visible: root.operation === "split_shot"
                placeholderText: qsTr("前半镜头时长（秒）")
                Accessible.name: placeholderText
                onTextEdited: { root.preview = ({}); confirmed.checked = false }
            }
            Label {
                Layout.fillWidth: true
                text: root.preview.summary || (root.splitting && !root.choices.length ? qsTr("需要至少两场或两个段落才能拆分。") : "")
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
            CheckBox {
                id: confirmed
                objectName: "structureConfirmed"
                text: qsTr("已核对范围，确认调整")
                enabled: !!root.preview.summary
            }
            Label {
                Layout.fillWidth: true
                text: root.controller.errorMessage
                color: "#E48A82"
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
    }
    footer: DialogButtonBox {
        Button { text: qsTr("取消"); onClicked: root.close() }
        Button {
            objectName: "structureApply"
            text: qsTr("确认并保存")
            enabled: confirmed.checked && !!root.preview.summary
            onClicked: {
                if (root.controller.applyStoryStructure(root.baseline, root.operation, root.targetId, root.boundaryId())) root.close()
            }
        }
    }
}
