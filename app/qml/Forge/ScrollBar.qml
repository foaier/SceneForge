import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.ScrollBar {
    id: bar
    padding: 2
    contentItem: Rectangle {
        implicitWidth: 7
        implicitHeight: 7
        radius: 4
        color: bar.pressed ? Theme.accent : bar.hovered ? Theme.secondary : "#637188"
        opacity: bar.size < 0.999 || bar.policy === Basic.ScrollBar.AlwaysOn ? (bar.active ? 1 : 0.65) : 0
        Behavior on opacity { NumberAnimation { duration: 130 } }
    }
}
