import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Templates as T

Basic.DialogButtonBox {
    id: box
    spacing: 8
    padding: 12
    horizontalPadding: 18
    alignment: Qt.AlignRight
    delegate: Button {
        implicitWidth: Math.max(80, implicitContentWidth + 24)
        primaryAction: T.DialogButtonBox.buttonRole === T.DialogButtonBox.AcceptRole
                     || T.DialogButtonBox.buttonRole === T.DialogButtonBox.YesRole
    }
    // Portable builds omit Qt's translation catalogs. Keep Qt's native roles,
    // including Escape handling, when localizing the built-in actions.
    Component.onCompleted: {
        for (let pair of [[T.DialogButtonBox.Ok, qsTr("确定")], [T.DialogButtonBox.Yes, qsTr("确认")],
                          [T.DialogButtonBox.Cancel, qsTr("取消")], [T.DialogButtonBox.Close, qsTr("关闭")],
                          [T.DialogButtonBox.Discard, qsTr("放弃")]]) {
            const action = standardButton(pair[0])
            if (action) action.text = pair[1]
        }
    }
    background: Item {
        Rectangle { x: 1; width: parent.width - 2; height: 1; color: Theme.border }
    }
}
