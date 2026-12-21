import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Templates as T

Basic.Dialog {
    id: control
    padding: 18
    verticalPadding: 14
    // A popup can also be hosted by a plain Qt window. Bind the palette
    // roles directly so they survive reparenting onto its overlay.
    palette.window: Theme.panel
    palette.windowText: Theme.text
    palette.base: Theme.field
    palette.alternateBase: Theme.raised
    palette.text: Theme.text
    palette.placeholderText: Theme.muted
    palette.button: Theme.raised
    palette.buttonText: Theme.text
    palette.brightText: Theme.accent
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.ink
    palette.mid: Theme.outline
    palette.midlight: Theme.border
    palette.light: Theme.hover
    palette.dark: Theme.canvas
    palette.disabled.windowText: Theme.disabled
    palette.disabled.text: Theme.disabled
    palette.disabled.buttonText: Theme.disabled
    font.family: Theme.family
    font.pixelSize: Theme.body
    anchors.centerIn: parent
    background: Rectangle {
        radius: 12
        color: Theme.panel
        border.color: Theme.outline
    }
    header: Basic.Label {
        visible: control.title.length > 0
        text: control.title
        textFormat: Text.PlainText
        color: Theme.text
        elide: Text.ElideRight
        font.pixelSize: 17
        font.weight: Font.DemiBold
        padding: 15
        leftPadding: 30
        background: Item {
            Rectangle {
                x: 18; y: (parent.height - height) / 2
                width: 3; height: 17; radius: 1.5
                color: Theme.accent
            }
            Rectangle {
                x: 1; width: parent.width - 2
                height: 1; anchors.bottom: parent.bottom
                color: Theme.border
            }
        }
    }
    footer: DialogButtonBox { visible: count > 0 }
    T.Overlay.modal: Rectangle { color: "#A0080B10" }
}
