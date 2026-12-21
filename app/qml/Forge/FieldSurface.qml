import QtQuick

Rectangle {
    required property bool focused
    required property bool hovered
    implicitWidth: 148
    implicitHeight: Theme.controlHeight
    radius: Theme.corner
    color: enabled ? Theme.field : Theme.chrome
    border.color: focused ? Theme.accent : hovered && enabled ? "#687C94" : Theme.outline
    border.width: focused ? 2 : 1
}
