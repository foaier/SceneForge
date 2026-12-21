import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: control
    // DialogButtonBox manages highlighted based on the standard role.
    property bool primaryAction: false
    readonly property bool prominent: primaryAction || highlighted
    horizontalPadding: 12
    verticalPadding: 6
    spacing: 6
    icon.width: 16
    icon.height: 16
    font.weight: prominent || checked ? Font.DemiBold : Font.Normal
    opacity: enabled ? 1 : 0.62
    palette.buttonText: prominent ? Theme.ink : flat && !hovered ? Theme.secondary : Theme.text
    palette.brightText: !enabled ? Theme.secondary : prominent ? Theme.ink : Theme.accent
    palette.disabled.brightText: Theme.disabled
    palette.disabled.buttonText: Theme.disabled

    background: Rectangle {
        implicitHeight: Theme.controlHeight
        implicitWidth: 48
        radius: Theme.corner
        color: {
            if (!control.enabled) return control.flat ? "transparent" : "#232A34"
            if (control.prominent) return control.down ? "#DEA159" : control.hovered ? "#FFCE8C" : Theme.accent
            if (control.down) return Theme.field
            if (control.checked) return control.hovered ? "#50412E" : Theme.selected
            if (control.hovered) return Theme.hover
            return control.flat ? "transparent" : Theme.raised
        }
        border.width: control.visualFocus ? 2 : 1
        border.color: {
            if (control.visualFocus) return control.prominent ? Theme.text : Theme.accent
            if (!control.enabled || control.prominent) return "transparent"
            if (control.checked) return "#AC814E"
            if (control.flat) return "transparent"
            return control.hovered ? "#607189" : Theme.outline
        }
        Behavior on color { ColorAnimation { duration: 90 } }
    }
}
