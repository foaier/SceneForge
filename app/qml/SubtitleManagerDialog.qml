import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

pragma ComponentBehavior: Bound

Dialog {
    id: dialog
    objectName: "subtitleManagerDialog"
    required property var projects
    required property var previewController
    property string selectedTrackId: ""
    property string importLanguage: "中文"
    property string pendingExportTrackId: ""
    property string pendingExportFormat: "srt"
    property string pendingExportPath: ""
    property string fileMessage: ""
    function showTrack(id) { selectedTrackId = id; open() }
    function addSegment(trackId) { editor.showNewSegment(trackId) }
    function editSegment(trackId, segmentId) { editor.showSegment(trackId, segmentId) }
    function chooseExport(id, format) {
        pendingExportTrackId = id; pendingExportFormat = format; exportFile.pendingFormat = format; exportFile.open()
    }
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
    SubtitleSegmentDialog { id: editor; projects: dialog.projects; previewController: dialog.previewController
        onInspectLine: function(lineId) { dialog.inspectLine(lineId) } }
    FileDialog {
        id: importFile; title: qsTr("导入 SRT 或 WebVTT 字幕"); fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("字幕文件 (*.srt *.vtt)"), qsTr("所有文件 (*)")]
        onAccepted: {
            var path = selectedFile.toString()
            var format = path.toLowerCase().endsWith(".vtt") ? "vtt" : "srt"
            if (!dialog.projects.importSubtitleTrack(path, dialog.importLanguage, format)) dialog.fileMessage = dialog.projects.errorMessage
        }
    }
    FileDialog {
        id: exportFile; title: qsTr("导出纯文本字幕"); fileMode: FileDialog.SaveFile
        property string pendingFormat: "srt"
        defaultSuffix: pendingFormat
        nameFilters: pendingFormat === "vtt" ? [qsTr("WebVTT (*.vtt)")] : [qsTr("SubRip (*.srt)")]
        onAccepted: {
            dialog.pendingExportPath = selectedFile.toString()
            exportConfirmation.open()
        }
    }
    Dialog {
        id: exportConfirmation
        objectName: "subtitleExportLossConfirmation"
        title: qsTr("确认纯文本字幕导出")
        modal: true; parent: Overlay.overlay; anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.Cancel
        Label {
            width: Math.min(560, exportConfirmation.width - 32)
            wrapMode: Text.Wrap
            text: dialog.pendingExportFormat === "srt"
                ? qsTr("SRT 只包含正文和时间。说话人、字幕用途、样式和动画不会写入文件，编号将按当前时间顺序重新生成。要继续吗？")
                : qsTr("WebVTT 只包含纯文本正文和时间。说话人、字幕用途、样式和动画不会写入文件；不支持的标记或实体会阻止导出。要继续吗？")
        }
        onAccepted: {
            if (!dialog.projects.exportSubtitleTrack(dialog.pendingExportTrackId, dialog.pendingExportPath, dialog.pendingExportFormat))
                dialog.fileMessage = dialog.projects.errorMessage
            else dialog.fileMessage = dialog.projects.operationMessage
        }
    }
    MessageDialog { id: fileNotice; title: qsTr("字幕文件"); text: dialog.fileMessage; onAccepted: dialog.fileMessage = "" }
    Connections { target: dialog; function onFileMessageChanged() { if (dialog.fileMessage) fileNotice.open() } }
    contentItem: ColumnLayout {
        Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
            text: qsTr("在逐句对白中，从已采用的录音创建字幕草案。每轨使用一种语言和同一时间零点；字幕独立编辑，确认对应关系后仍需试听及检查实际画面和口型。")
        }
        RowLayout {
            Layout.fillWidth: true
            TextField { id: language; objectName: "subtitleImportLanguage"; Layout.fillWidth: true; text: dialog.importLanguage
                Accessible.name: qsTr("导入字幕语言"); placeholderText: qsTr("语言，例如 中文、English"); onTextEdited: dialog.importLanguage = text }
            Button { objectName: "createSubtitleTrack"; text: qsTr("新建空白字幕轨"); Accessible.name: text
                enabled: dialog.importLanguage.trim().length > 0
                onClicked: if (!dialog.projects.createSubtitleTrack(dialog.importLanguage)) dialog.fileMessage = dialog.projects.errorMessage }
            Button { objectName: "importSubtitleTrack"; text: qsTr("导入 SRT/VTT"); Accessible.name: text
                enabled: dialog.importLanguage.trim().length > 0; onClicked: importFile.open() }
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
                        RowLayout {
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; text: trackGroup.modelData.language + " · " + trackGroup.modelData.coordinateLabel; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#D8B575" }
                            Button { objectName: "addSubtitle_" + trackGroup.modelData.id; text: qsTr("新增字幕"); Accessible.name: text
                                onClicked: dialog.addSegment(trackGroup.modelData.id) }
                            Button { objectName: "exportSrt_" + trackGroup.modelData.id; text: qsTr("导出 SRT"); Accessible.name: text
                                onClicked: dialog.chooseExport(trackGroup.modelData.id, "srt") }
                            Button { objectName: "exportVtt_" + trackGroup.modelData.id; text: qsTr("导出 VTT"); Accessible.name: text
                                onClicked: dialog.chooseExport(trackGroup.modelData.id, "vtt") }
                        }
                        Repeater {
                            model: trackGroup.modelData.segments
                            delegate: Frame {
                                id: cueItem
                                required property var modelData
                                Layout.fillWidth: true
                                background: Rectangle { color: "#222428"; border.color: "#3A3D42"; radius: 5 }
                                ColumnLayout {
                                    anchors.fill: parent
                                    Label { Layout.fillWidth: true; text: cueItem.modelData.speaker + " · " + cueItem.modelData.startMilliseconds + "–" + cueItem.modelData.endMilliseconds + qsTr(" 毫秒"); textFormat: Text.PlainText; wrapMode: Text.Wrap }
                                    Label { Layout.fillWidth: true; text: cueItem.modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                                    Label { Layout.fillWidth: true; text: cueItem.modelData.message + (cueItem.modelData.differences ? "；" + cueItem.modelData.differences : ""); textFormat: Text.PlainText; wrapMode: Text.Wrap; color: cueItem.modelData.status === "reviewed" ? "#A5A8AE" : "#D8B575" }
                                    RowLayout {
                                        Button { objectName: "moveSubtitleEarlier_" + cueItem.modelData.id; text: qsTr("上移"); Accessible.name: text
                                            onClicked: if (!dialog.projects.reorderSubtitleSegment(dialog.projects.subtitleTrackSnapshot(trackGroup.modelData.id), cueItem.modelData.id, -1)) dialog.fileMessage = dialog.projects.errorMessage }
                                        Button { objectName: "moveSubtitleLater_" + cueItem.modelData.id; text: qsTr("下移"); Accessible.name: text
                                            onClicked: if (!dialog.projects.reorderSubtitleSegment(dialog.projects.subtitleTrackSnapshot(trackGroup.modelData.id), cueItem.modelData.id, 1)) dialog.fileMessage = dialog.projects.errorMessage }
                                        Button { objectName: "editSubtitle_" + cueItem.modelData.id; text: qsTr("编辑与复核"); Accessible.name: qsTr("编辑字幕：") + cueItem.modelData.text.slice(0, 40); onClicked: dialog.editSegment(trackGroup.modelData.id, cueItem.modelData.id) }
                                    }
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
