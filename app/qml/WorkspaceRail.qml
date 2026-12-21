import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

Rectangle {
    id: rail
    required property var sections
    required property var viewport
    property bool compact: false
    signal launch(string action)
    color: Theme.chrome
    implicitWidth: compact ? 64 : 186
    property int requestedIndex: -1
    readonly property int currentSection: {
        if (!visible || !viewport) return -1
        if (viewport.atYEnd) {
            const last = sections[requestedIndex]
            if (last && last.target && last.target.visible && last.target.y >= viewport.contentY)
                return requestedIndex
            return sections.length - 1
        }
        const offset = viewport.contentY + 24
        let current = 0
        for (let i = 0; i < sections.length; ++i) {
            const section = sections[i].target
            if (section && section.visible && section.y <= offset) current = i
        }
        return current
    }

    onCurrentSectionChanged: Qt.callLater(revealSelection)
    function revealSelection() {
        if (!visible || currentSection < 0) return
        const row = links.itemAt(currentSection)
        if (!row) return
        const list = scroll.contentItem
        if (row.y < list.contentY) list.contentY = row.y
        else if (row.y + row.height + 20 > list.contentY + list.height)
            list.contentY = row.y + row.height + 20 - list.height
    }

    function navigate(index) {
        const entry = sections[index]
        if (!entry.target) {
            launch(entry.key)
            return
        }
        requestedIndex = index
        viewport.contentY = Math.min(Math.max(0, viewport.contentHeight - viewport.height),
                                     Math.max(0, entry.target.y - 20))
    }

    Rectangle { width: 1; color: Theme.border; height: parent.height; anchors.right: parent.right }
    ScrollView {
        id: scroll
        rightPadding: 0
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        contentHeight: items.implicitHeight + 20
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        Column {
            id: items
            y: 10
            x: 10
            width: scroll.availableWidth - 20
            spacing: 3
            Repeater {
                id: links
                model: rail.sections
                delegate: Column {
                    id: entry
                    required property var modelData
                    required property int index
                    visible: !modelData.target || modelData.target.visible
                    width: items.width
                    Item {
                        visible: !!entry.modelData.group
                        width: parent.width
                        height: rail.compact ? 14 : 32
                        Label {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            visible: !rail.compact
                            text: entry.modelData.group || ""
                            color: Theme.muted; font.pixelSize: 12
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            visible: rail.compact
                            width: 24; height: 1; color: Theme.border
                        }
                    }
                    Button {
                        id: jump
                        objectName: "navigate_" + entry.modelData.key
                        width: parent.width
                        height: rail.height < 650 ? 32 : 36
                        text: entry.modelData.label
                        Accessible.name: text
                        Accessible.selected: rail.currentSection === entry.index
                        ToolTip.visible: rail.compact && (hovered || visualFocus)
                        ToolTip.text: text
                        ToolTip.delay: 250
                        flat: true
                        checked: rail.currentSection === entry.index
                        horizontalPadding: 0
                        contentItem: RowLayout {
                            spacing: 11
                            Image {
                                Layout.leftMargin: rail.compact ? Math.round((jump.width - 18) / 2) : 12
                                source: "icons/" + entry.modelData.icon + ".svg"
                                sourceSize.width: 18; sourceSize.height: 18
                                opacity: jump.checked || jump.hovered ? 1 : 0.69
                            }
                            Label {
                                visible: !rail.compact
                                Layout.fillWidth: true
                                text: jump.text
                                font.weight: jump.checked ? Font.DemiBold : Font.Normal
                                color: jump.checked ? Theme.accent : jump.hovered ? Theme.text : Theme.secondary
                            }
                        }
                        background: Rectangle {
                            radius: 6
                            color: jump.checked ? Theme.selected : jump.hovered ? Theme.raised : "transparent"
                            border.color: jump.visualFocus ? Theme.accent : "transparent"
                            Rectangle {
                                visible: jump.checked; color: Theme.accent
                                anchors.verticalCenter: parent.verticalCenter
                                width: 3; height: 17; radius: 1
                            }
                        }
                        onClicked: rail.navigate(entry.index)
                    }
                }
            }
        }
    }
}
