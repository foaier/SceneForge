import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ComboBox {
    id: control
    spacing: 6
    delegate: ItemDelegate {
        required property int index
        width: ListView.view.width
        text: control.textAt(index)
        highlighted: control.highlightedIndex === index
        font.weight: control.currentIndex === index ? Font.DemiBold : Font.Normal
    }
    padding: 6
    indicator: Item {
        implicitWidth: 18
        implicitHeight: 16
        x: control.mirrored ? 6 : control.width - width - 6
        y: (control.height - height) / 2
        rotation: control.down ? 180 : 0
        Rectangle {
            x: 5; y: 3; width: 8; height: 8; rotation: 45
            color: "transparent"
            border.width: 2
            border.color: control.enabled ? Theme.secondary : Theme.disabled
            Rectangle { width: 8; height: 8; x: -2; y: -2; color: control.enabled ? Theme.field : Theme.chrome }
        }
    }
    background: FieldSurface {
        implicitWidth: 116
        focused: control.activeFocus || control.down
        hovered: control.hovered
    }
}
