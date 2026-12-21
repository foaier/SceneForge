import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

// 逐项选择已启用类别中的资料；排除记录独立保存，切换类别不会重新选入资料。
ColumnLayout {
    id: root
    required property var sources
    required property var excludedSourceIds
    signal selectionChanged(string sourceId, bool included)

    function sourceLabel(source) {
        const types = { shots: qsTr("镜头"), scenes: qsTr("场次"),
            scriptBlocks: qsTr("剧本段落"), bibleItems: qsTr("创作设定"),
            projectBrief: qsTr("作品简报"), episodeBrief: qsTr("剧集简报") }
        const content = source.content || ({})
        const excerpt = (content.text || content.description || "").replace(/\s+/g, " ")
        return (types[source.type] || qsTr("资料")) + " · " + source.title
            + (excerpt ? " · " + excerpt.substring(0, 100) : "")
    }

    Label {
        Layout.fillWidth: true
        text: qsTr("可取消勾选某一项资料。批量生成时，同一资料的选择对本场所有相关镜头生效。")
        color: Theme.secondary
        wrapMode: Text.WordWrap
    }
    Repeater {
        objectName: "videoContextSourceRepeater"
        model: root.sources
        delegate: CheckBox {
            required property var modelData
            Layout.fillWidth: true
            objectName: "videoContextSource_" + modelData.id
            text: root.sourceLabel(modelData)
            Accessible.name: text
            contentItem: Text {
                text: parent.text
                color: Theme.text
                font: parent.font
                leftPadding: parent.indicator.width + parent.spacing
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.WordWrap
            }
            checked: root.excludedSourceIds.indexOf(modelData.id) < 0
            onToggled: root.selectionChanged(modelData.id, checked)
        }
    }
    Label {
        Layout.fillWidth: true
        visible: root.sources.length === 0
        text: qsTr("当前类别没有可用资料；可调整类别或继续填写生成要求。")
        color: Theme.secondary
        wrapMode: Text.WordWrap
    }
}
