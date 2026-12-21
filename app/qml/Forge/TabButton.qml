import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TabButton {
    id: control
    palette.brightText: Theme.secondary
    palette.windowText: Theme.accent
    background: Rectangle {
        implicitHeight: 36
        color: control.hovered ? Theme.hover : control.checked ? Theme.raised : Theme.chrome
        border.color: control.visualFocus ? Theme.accent : "transparent"
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width; height: 2
            color: control.checked ? Theme.accent : Theme.border
        }
    }
}
