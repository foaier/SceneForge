import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "subtitleManagerDialog"
    required property var projects
    property string selectedTrackId: ""
    function showTrack(id) { selectedTrackId = id; open() }
    onClosed: selectedTrackId = ""
    signal inspectLine(string lineId)
    title: qsTr("字幕与配音对照")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(860, parent.width - 32); height: Math.min(660, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18 }
    SubtitleSegmentDialog { id: editor; projects: dialog.projects; onInspectLine: function(lineId) { dialog.inspectLine(lineId) } }
    contentItem: ColumnLayout {
        Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
            text: qsTr("在逐句对白中，从已采用的录音创建字幕草案。每轨使用一种语言和同一时间零点；字幕独立编辑，确认对应关系后仍需试听及检查实际画面和口型。")
        }
        ScrollView {
            id: scroll
            Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth
                Label { visible: dialog.projects.subtitleTracks.length === 0; text: qsTr("本集尚未创建字幕草案。"); padding: 12 }
                Repeater {
                    model: dialog.projects.subtitleTracks.filter(function(track) { return !dialog.selectedTrackId || track.id === dialog.selectedTrackId })
                    delegate: ColumnLayout {
                        id: trackGroup
                        required property var modelData
                        Layout.fillWidth: true
                        Label { Layout.fillWidth: true; text: trackGroup.modelData.language + " · " + trackGroup.modelData.coordinateLabel; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#D8B575" }
                        Repeater {
                            model: trackGroup.modelData.segments
                            delegate: Frame {
                                required property var modelData
                                Layout.fillWidth: true
                                background: Rectangle { color: "#222428"; border.color: "#3A3D42"; radius: 5 }
                                ColumnLayout {
                                    anchors.fill: parent
                                    Label { Layout.fillWidth: true; text: modelData.speaker + " · " + modelData.startMilliseconds + "–" + modelData.endMilliseconds + qsTr(" 毫秒"); textFormat: Text.PlainText; wrapMode: Text.Wrap }
                                    Label { Layout.fillWidth: true; text: modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                                    Label { Layout.fillWidth: true; text: modelData.message + (modelData.differences ? "；" + modelData.differences : ""); textFormat: Text.PlainText; wrapMode: Text.Wrap; color: modelData.status === "reviewed" ? "#A5A8AE" : "#D8B575" }
                                    Button { objectName: "editSubtitle_" + modelData.id; text: qsTr("编辑与复核"); Accessible.name: qsTr("编辑字幕：") + modelData.text.slice(0, 40); onClicked: editor.showSegment(trackGroup.modelData.id, modelData.id) }
                                }
                            }
                        }
                    }
                }
            }
        }
        Button { text: qsTr("关闭"); Accessible.name: text; Layout.alignment: Qt.AlignRight; onClicked: dialog.close() }
    }
}
