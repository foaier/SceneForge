import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.MenuItem {
    id: control
    padding: 8
    background: Rectangle {
        implicitHeight: 34
        radius: 4
        color: control.highlighted ? Theme.hover : "transparent"
        border.color: control.visualFocus ? Theme.accent : "transparent"
    }
}
