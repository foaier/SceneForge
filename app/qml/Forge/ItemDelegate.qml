import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ItemDelegate {
    id: control
    padding: 9
    palette.highlightedText: Theme.accent
    background: Rectangle {
        implicitHeight: Theme.controlHeight
        radius: Theme.corner
        color: control.highlighted || control.checked ? Theme.selected : control.hovered ? Theme.hover : Theme.raised
        border.color: control.visualFocus ? Theme.accent : "transparent"
    }
}
