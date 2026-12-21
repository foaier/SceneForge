import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: root
    required property var choices
    required property var selectedIds
    signal selectionChanged(var ids)
    readonly property var kinds: [
        { key: "", label: qsTr("全部") }, { key: "selected", label: qsTr("已选") },
        { key: "character", label: qsTr("角色") }, { key: "location", label: qsTr("地点") },
        { key: "prop", label: qsTr("道具") }, { key: "localization_term", label: qsTr("本地化词条") }
    ]
    readonly property var detailLabels: ({ identity: qsTr("身份"), goal: qsTr("目标"), motivation: qsTr("动机"),
        conflict: qsTr("冲突"), experience: qsTr("经历"), personality: qsTr("性格"), speechStyle: qsTr("说话方式"),
        appearance: qsTr("外观"), relationships: qsTr("人物关系"), growth: qsTr("成长"), function: qsTr("功能"),
        timeConditions: qsTr("时间条件"), visualFeatures: qsTr("视觉特征"), availableProps: qsTr("可用道具"),
        limitations: qsTr("限制"), owner: qsTr("归属"), constraints: qsTr("约束"),
        sourceLanguage: qsTr("原文语言"), targetLanguage: qsTr("目标语言"), translatedTerm: qsTr("建议译名"),
        tone: qsTr("语气／用法"), usageNotes: qsTr("语境备注") })
    readonly property var filtered: choices.filter(item => {
        var kind = kinds[category.currentIndex].key
        var phrase = search.text.trim().toLowerCase()
        return (kind === "" || (kind === "selected" ? selectedIds.includes(item.id) : item.itemType === kind))
            && (phrase === "" || (item.name + " " + item.description).toLowerCase().includes(phrase))
    })
    function reset() { search.text = ""; category.currentIndex = 0 }
    function typeLabel(key) { return kinds.find(item => item.key === key).label }
    function statusLabel(key) {
        return ({ confirmed: qsTr("确定"), provisional: qsTr("暂定"), undecided: qsTr("待决定"), immutable: qsTr("禁止改变") })[key] || key
    }
    function description(item) {
        var lines = [item.description || qsTr("暂无说明")]
        Object.keys(item.details || {}).forEach(key => {
            if (item.details[key]) lines.push((detailLabels[key] || key) + "：" + item.details[key])
        })
        ;(item.references || []).forEach(ref => lines.push(qsTr("来源：%1\n用途：%2").arg(ref.source).arg(ref.purpose)))
        return lines.join("\n")
    }
    function toggle(id, checked) {
        var next = selectedIds.slice()
        if (checked && !next.includes(id)) next.push(id)
        if (!checked) next = next.filter(value => value !== id)
        // “已选”视图取消后条目会移除，将焦点放回搜索以继续键盘操作。
        if (!checked && kinds[category.currentIndex].key === "selected") search.forceActiveFocus(Qt.TabFocusReason)
        selectionChanged(next)
    }
    function reveal(item) {
        var viewport = scroll.contentItem
        var point = item.mapToItem(viewport.contentItem, 0, 0)
        if (point.y < viewport.contentY) viewport.contentY = Math.max(0, point.y - 8)
        else if (point.y + item.height > viewport.contentY + viewport.height)
            viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, point.y + item.height - viewport.height + 8))
    }
    RowLayout {
        Layout.fillWidth: true
        TextField {
            id: search
            objectName: "sceneBibleSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("搜索设定名称或说明")
            Accessible.name: qsTr("搜索场次可选设定")
            selectByMouse: true
        }
        ComboBox {
            id: category
            objectName: "sceneBibleCategory"
            model: root.kinds
            textRole: "label"
            Accessible.name: qsTr("筛选设定类别")
        }
        Label { text: qsTr("已选 %1").arg(root.selectedIds.length) }
    }
    Label {
        Layout.fillWidth: true
        visible: root.filtered.length === 0
        text: root.choices.length === 0 ? qsTr("还没有角色、地点或道具设定。可先取消，在创作圣经中添加。") : qsTr("没有符合筛选条件的设定。")
        wrapMode: Text.Wrap
    }
    ScrollView {
        id: scroll
        objectName: "sceneBibleScroll"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 8
            Repeater {
                model: root.filtered
                delegate: Rectangle {
                    id: card
                    required property var modelData
                    property bool expanded: false
                    Layout.fillWidth: true
                    implicitHeight: content.implicitHeight + 16
                    color: Theme.field
                    border.color: Theme.border
                    radius: 4
                    ColumnLayout {
                        id: content
                        anchors.fill: parent
                        anchors.margins: 8
                        RowLayout {
                            Layout.fillWidth: true
                            CheckBox {
                                id: selection
                                objectName: "sceneBibleSelect_" + card.modelData.id
                                Layout.fillWidth: true
                                text: root.typeLabel(card.modelData.itemType) + " · " + card.modelData.name
                                Accessible.name: text
                                checked: root.selectedIds.includes(card.modelData.id)
                                contentItem: Text {
                                    text: selection.text
                                    textFormat: Text.PlainText
                                    color: Theme.text
                                    leftPadding: selection.indicator.width + selection.spacing
                                    verticalAlignment: Text.AlignVCenter
                                    wrapMode: Text.Wrap
                                }
                                onToggled: root.toggle(card.modelData.id, checked)
                                onActiveFocusChanged: if (activeFocus) root.reveal(this)
                            }
                            Label { text: root.statusLabel(card.modelData.certaintyStatus); color: Theme.secondary }
                            Button {
                                objectName: "sceneBibleDetails_" + card.modelData.id
                                text: card.expanded ? qsTr("收起") : qsTr("查看设定")
                                onClicked: card.expanded = !card.expanded
                                onActiveFocusChanged: if (activeFocus) root.reveal(this)
                            }
                        }
                        Label {
                            objectName: "sceneBibleDescription_" + card.modelData.id
                            Layout.fillWidth: true
                            visible: card.expanded
                            text: root.description(card.modelData)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: Theme.text
                        }
                    }
                }
            }
        }
    }
}
