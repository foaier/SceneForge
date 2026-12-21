import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TextField {
    id: control
    padding: 6
    leftPadding: 10
    rightPadding: 10
    background: FieldSurface { focused: control.activeFocus; hovered: control.hovered }
}
