import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.CheckBox {
    id: control
    padding: 4
    spacing: 8
    indicator: Rectangle {
        implicitWidth: 17
        implicitHeight: 17
        x: !control.text ? (control.width - width) / 2 : control.mirrored ?
            control.width - width - control.rightPadding : control.leftPadding
        y: (control.height - height) / 2
        radius: 4
        color: control.checkState === Qt.Unchecked ? Theme.field : control.enabled ? Theme.accent : Theme.disabled
        border.color: control.visualFocus ? Theme.text : control.checked || control.hovered ? Theme.accent : "#69798F"
        border.width: control.visualFocus ? 2 : 1
        Rectangle {
            anchors.centerIn: parent
            visible: control.checkState === Qt.PartiallyChecked
            width: 9; height: 2; color: Theme.ink
        }
        Item {
            visible: control.checkState === Qt.Checked
            x: 3; y: 7; width: 11; height: 5; rotation: -45
            Rectangle { width: 2; height: parent.height; color: Theme.ink }
            Rectangle { width: parent.width; height: 2; anchors.bottom: parent.bottom; color: Theme.ink }
        }
    }
}
