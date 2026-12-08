import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceLimitedSourceDialog"
    required property var sources
    property string token: ""
    title: qsTr("确认素材处理限制")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(690, parent.width - 32); height: Math.min(670, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showReview() { token = sources.reviewToken; accepted.checked = false; open() }
    onClosed: { if (sources.status === "confirmation_required") sources.clearReview() }
    Connections {
        target: dialog.sources
        function onChanged() { if (dialog.visible && (dialog.sources.status !== "confirmation_required" || dialog.token !== dialog.sources.reviewToken)) dialog.close() }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ScrollView {
        id: scroll; contentWidth: availableWidth; clip: true
        ColumnLayout {
            width: scroll.availableWidth; spacing: 12
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("%1 · 有限支持\n当前尚未添加片段。以下限制只对应本次素材、媒体流和版本设置。").arg(dialog.sources.supportReport.sourceName || "") }
            Label { objectName: "limitedSourceDescription"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.sources.supportReport.description || "" }
            CheckBox { id: accepted; objectName: "acceptLimitedSource"; Layout.fillWidth: true; text: qsTr("我已查看上述限制，确认按这些条件添加此片段"); Accessible.name: text
                contentItem: Label { text: parent.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; leftPadding: 40 } }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "confirmLimitedSource"; text: qsTr("确认并重新核验原件"); Accessible.name: text
            enabled: accepted.checked && dialog.sources.status === "confirmation_required" && dialog.token === dialog.sources.reviewToken
            onClicked: { if (dialog.sources.confirmLimited(dialog.token, accepted.checked)) dialog.close() } }
        Button { objectName: "cancelLimitedSource"; text: qsTr("取消添加"); Accessible.name: text; onClicked: dialog.close() }
    }
}
