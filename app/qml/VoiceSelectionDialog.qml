import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "voiceSelectionDialog"
    required property var projects
    required property var audio
    property string lineId: ""
    property string candidateId: ""
    property var baseline: ({})
    property var selection: baseline.selection || ({})
    property string localError: ""
    signal saved()
    title: qsTr("将候选声音用于角色")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(640, parent.width - 32); height: Math.min(540, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"; palette.base: "#1E2023"
    palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function showCandidate(line, candidate) {
        lineId = line; candidateId = candidate; scope.currentIndex = 0
        reload(); open()
    }
    function reload() {
        baseline = projects.dialogueVoiceSelectionSnapshot(lineId, candidateId, scope.currentIndex === 1)
        localError = baseline.selection ? "" : qsTr("候选或角色已变化，或候选无法使用。请关闭并重新核对。")
    }
    onClosed: audio.cancel()
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 12
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: qsTr("角色：%1 · 对白语言：%2").arg((dialog.baseline.profile || {}).characterName || "").arg((dialog.baseline.profile || {}).language || "") }
                Label {
                    objectName: "voiceSelectionSummary"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("系统声音：%1\n声音语言：%2\n语速：%3").arg(dialog.selection.voiceName || "").arg(dialog.selection.voiceLanguage || "").arg(dialog.selection.rate || 0)
                }
                ComboBox {
                    id: scope; objectName: "voiceSelectionScope"; Layout.fillWidth: true; model: [qsTr("全作品，各集沿用"), qsTr("仅当前集覆盖")]
                    Accessible.name: qsTr("角色声音选择适用范围"); enabled: !dialog.audio.busy
                    onActivated: dialog.reload(); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("请先试听确认声音，再保存此角色与语言的选择。全作品选择不会覆盖已有单集设定。已保存的文字表演要求保留。") }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"; text: qsTr("该选择用于后续本机生成的预选。已有配音会提示复核，音频和采用状态保持原样。本操作不确认使用权，也不自动采用此候选。") }
                Flow {
                    Layout.fillWidth: true; spacing: 6
                    Button { objectName: "previewVoiceSelection"; text: qsTr("试听此候选"); Accessible.name: text; enabled: !!dialog.baseline.selection && !dialog.audio.busy; onClicked: dialog.audio.preview(dialog.lineId, dialog.candidateId) }
                    Button { text: qsTr("停止试听"); enabled: dialog.audio.busy; onClicked: dialog.audio.cancel() }
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.localError || dialog.audio.message; color: dialog.localError ? "#EF9A9A" : "#A5A8AE"; Accessible.name: text }
        RowLayout {
            Button { objectName: "cancelVoiceSelection"; text: qsTr("取消"); onClicked: dialog.close() }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "saveVoiceSelection"; text: qsTr("确认保存声音选择"); Accessible.name: text
                enabled: !!dialog.baseline.selection && !(dialog.baseline.profile || {}).readOnly && !dialog.audio.busy
                onClicked: {
                    if (dialog.projects.saveDialogueVoiceSelection(dialog.baseline)) { dialog.saved(); dialog.close() }
                    else dialog.localError = dialog.projects.errorMessage
                }
            }
        }
    }
}
