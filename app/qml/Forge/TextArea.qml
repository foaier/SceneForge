import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TextArea {
    id: control
    padding: 10
    background: FieldSurface {
        implicitHeight: 72
        focused: control.activeFocus
        hovered: control.hovered
    }
}
