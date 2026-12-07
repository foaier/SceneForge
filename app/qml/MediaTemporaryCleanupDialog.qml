import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "mediaTemporaryCleanupDialog"
    required property var cleaner
    title: qsTr("临时媒体清理")
    parent: Overlay.overlay; anchors.centerIn: parent; modal: true; focus: true
    width: Math.min(660, parent.width - 32); height: Math.min(470, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"; palette.base: "#1E2023"
    palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18 }
    onClosed: cleaner.cancel()
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 12
                TextArea {
                    objectName: "mediaCleanupScope"; Layout.fillWidth: true; readOnly: true; selectByMouse: true
                    wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; Accessible.name: qsTr("临时媒体清理范围")
                    text: qsTr("回收已结束任务留下的录音解码、混音、画面预览和未保留语音副本。应用启动时会后台检查一次，也可在此重试。\n\n作品原件、已保留候选和正在使用的任务副本不在清理范围。未保留的预览不会在重新启动后恢复。没有归属记录的旧文件、未知内容及无法安全删除的目录会保留。")
                    onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
                Label {
                    objectName: "mediaCleanupReport"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: dialog.cleaner.report.inspected === undefined ? qsTr("尚无本次检查结果。")
                        : qsTr("已检查 %1 项；回收 %2 个任务目录；未取得任务锁 %3 项；保留待检查 %4 项。")
                            .arg(dialog.cleaner.report.inspected).arg(dialog.cleaner.report.removed)
                            .arg(dialog.cleaner.report.active).arg(dialog.cleaner.report.retained)
                    Accessible.name: text
                }
                BusyIndicator { running: dialog.cleaner.busy; visible: running; Accessible.name: qsTr("正在清理临时媒体") }
                Label { objectName: "mediaCleanupMessage"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"; text: dialog.cleaner.message; Accessible.name: text }
            }
        }
        Flow {
            Layout.fillWidth: true; spacing: 8
            Button { objectName: "startMediaCleanup"; text: qsTr("检查并清理"); enabled: !dialog.cleaner.busy; Accessible.name: text; onClicked: dialog.cleaner.start() }
            Button { objectName: "cancelMediaCleanup"; text: qsTr("取消清理"); enabled: dialog.cleaner.busy; Accessible.name: text; onClicked: dialog.cleaner.cancel() }
            Button { objectName: "closeMediaCleanup"; text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
        }
    }
}
