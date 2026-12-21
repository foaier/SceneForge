import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Templates as T

Basic.ScrollView {
    id: view
    // Keep a stable gutter even when a form grows after validation.
    rightPadding: 14
    T.ScrollBar.vertical: ScrollBar {
        parent: view
        x: view.mirrored ? 0 : view.width - width
        y: view.topPadding
        height: view.availableHeight
    }
    T.ScrollBar.horizontal: ScrollBar {
        parent: view
        visible: policy === T.ScrollBar.AlwaysOn || (policy !== T.ScrollBar.AlwaysOff && view.contentWidth > view.availableWidth + 1)
        x: view.leftPadding
        y: view.height - height
        width: view.availableWidth
    }
}
