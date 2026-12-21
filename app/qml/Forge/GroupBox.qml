import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.GroupBox {
    id: group
    padding: 12
    label: Basic.Label {
        x: group.leftPadding
        width: group.availableWidth
        text: group.title
        color: Theme.text
        font.weight: Font.DemiBold
        font.pixelSize: 14
        elide: Text.ElideRight
    }
    background: Rectangle {
        y: group.implicitLabelHeight + group.spacing
        height: group.height - y
        color: Theme.chrome
        radius: 8
        border.color: Theme.border
    }
}
