import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "dialoguePreviewDialog"
    required property var projects
    required property var preview
    property string lineId: ""
    property string candidateId: ""
    property var baseline: ({})
    property bool stale: false
    property bool formalMode: !!baseline.formalSubtitle
    property var cue: formalMode ? baseline.formalSubtitle.cue : baseline.savedSelection && baseline.savedSelection.link ? baseline.savedSelection.link.cue : ({})
    title: qsTr("逐句音画共同预览")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(960, parent.width - 32); height: Math.min(820, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function showPreview(line, candidate) {
        if (preview.busy) return
        preview.reset(); lineId = line; candidateId = candidate
        baseline = preview.context(line, candidate); stale = false; open()
    }
    function showSubtitle(trackId, segmentId) {
        if (preview.busy) return false
        preview.reset(); baseline = preview.subtitleContext(trackId, segmentId)
        if (!baseline.formalSubtitle) return false
        lineId = baseline.formalSubtitle.cue.dialogueId; candidateId = baseline.formalSubtitle.cue.candidateId
        videoChoice.model = [{id: "", sourceName: qsTr("请选择本次对照的镜头视频")}].concat((baseline.references || []).filter(x => x.mediaType === "video"))
        videoChoice.currentIndex = 0; stale = false; open()
        return true
    }
    function invalidate() { if (visible) { stale = true; preview.reset() } }
    onClosed: preview.reset()
    Connections {
        target: dialog.projects
        function onDraftChanged() { dialog.invalidate() }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId
                    || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close()
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("台词（%1）：%2\n录音：%3\n镜头：%4")
                        .arg(dialog.baseline.line ? dialog.baseline.line.language : "").arg(dialog.baseline.line ? dialog.baseline.line.text : "")
                        .arg(dialog.baseline.candidate ? dialog.baseline.candidate.title : "").arg(dialog.baseline.shotTitle || "")
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#A5A8AE"
                    visible: !dialog.formalMode
                    text: {
                        var link = dialog.baseline.savedSelection && dialog.baseline.savedSelection.link ? dialog.baseline.savedSelection.link : ({})
                        var refs = dialog.baseline.references || []
                        var video = refs.find(x => x.id === link.videoAssetId), subtitle = refs.find(x => x.id === link.subtitleAssetId)
                        return qsTr("视频：%1\n字幕：%2").arg(video ? video.sourceName : qsTr("未关联"))
                            .arg(subtitle ? subtitle.sourceName : qsTr("未关联"))
                    }
                }
                Label {
                    visible: dialog.formalMode; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"
                    text: dialog.formalMode ? qsTr("正式字幕（%1 · %2）：%3\n%4–%5 毫秒\n%6%7")
                        .arg(dialog.baseline.formalSubtitle.language).arg(dialog.baseline.formalSubtitle.coordinateLabel)
                        .arg(dialog.cue.text).arg(dialog.cue.startMilliseconds).arg(dialog.cue.endMilliseconds)
                        .arg(dialog.cue.message || "").arg(dialog.cue.differences ? "；" + dialog.cue.differences : "") : ""
                }
                ComboBox {
                    id: videoChoice; objectName: "subtitlePreviewVideo"; Layout.fillWidth: true
                    visible: dialog.formalMode; enabled: !dialog.stale && !dialog.preview.busy
                    textRole: "sourceName"; Accessible.name: qsTr("正式字幕本次对照的视频")
                    onActivated: dialog.preview.reset()
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"
                    visible: dialog.formalMode && !!dialog.baseline.subtitleError; text: dialog.baseline.subtitleError || ""
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
                    text: dialog.formalMode
                        ? qsTr("预览已保存的字幕段，只在本句录音范围内显示；段外内容与同轨其他字幕不播放。所选视频以第一帧为镜头零点，仅播放该录音。播放不会自动确认字幕对应关系、口型或听感；超出录音的字幕时间需另行核对。")
                        : qsTr("按已保存录音片段和画面位置播放，只播放该录音，视频原声不混入。字幕只显示已确认对应本句的字幕段。画面为缩略预览，色彩和实际设备延迟仍需复核。")
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"
                    visible: dialog.stale || !!dialog.baseline.candidate && dialog.baseline.candidate.stale
                    text: dialog.stale ? qsTr("作品内容已变化，请关闭并重新打开预览，核对范围后再播放。") : qsTr("录音的台词或声音要求可能过期，请对照试听。")
                }
                Rectangle {
                    id: picture; Layout.fillWidth: true; Layout.preferredHeight: Math.max(180, Math.min(380, width * 9 / 16))
                    color: "#111214"; border.color: "#3A3D42"
                    Image {
                        id: frame; objectName: "dialoguePreviewImage"; anchors.fill: parent; anchors.margins: 1
                        fillMode: Image.PreserveAspectFit; cache: false; asynchronous: false
                        source: dialog.preview.frameAvailable ? "image://dialogue-preview/" + dialog.preview.frameRevision : ""
                        Accessible.role: Accessible.Graphic; Accessible.name: qsTr("与所选对白录音对应的视频画面")
                    }
                    Label {
                        anchors.centerIn: parent; width: parent.width - 32; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                        visible: !dialog.preview.frameAvailable
                        text: dialog.preview.frameGap ? qsTr("当前录音位置没有视频帧") : dialog.preview.busy ? qsTr("正在准备或停止预览…") : qsTr("确认下方范围后开始预览")
                        color: "#A5A8AE"
                    }
                    Label {
                        objectName: "dialoguePreviewCaption"; anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                        width: parent.width - 32; padding: 8; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; textFormat: Text.PlainText
                        visible: dialog.preview.status === "playing" && !!dialog.cue.text
                            && dialog.preview.positionSeconds * 1000 >= dialog.cue.startMilliseconds
                            && dialog.preview.positionSeconds * 1000 < dialog.cue.endMilliseconds
                        text: dialog.cue.text || ""; color: "#FFFFFF"; background: Rectangle { color: "#B0000000" }
                    }
                }
                Label {
                    objectName: "dialoguePreviewPosition"; Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: qsTr("当前画面位置：%1 秒；本句开始：%2 秒；录音片段：%3 秒")
                        .arg(dialog.preview.positionSeconds.toFixed(3))
                        .arg(dialog.baseline.candidate ? (dialog.baseline.candidate.placementMilliseconds / 1000).toFixed(3) : "0")
                        .arg(dialog.baseline.candidate ? ((dialog.baseline.candidate.endFrame - dialog.baseline.candidate.firstFrame) / dialog.baseline.candidate.format.sampleRate).toFixed(3) : "0")
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#A5A8AE"; text: dialog.preview.message }
                Repeater {
                    model: (dialog.preview.report.findings || []).concat(dialog.preview.report.comparison ? dialog.preview.report.comparison.findings : [])
                    delegate: Label {
                        required property var modelData
                        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"; text: modelData.message
                    }
                }
            }
        }
        Flow {
            Layout.fillWidth: true; spacing: 8
            Button {
                objectName: "startDialoguePreview"; text: qsTr("确认范围并播放"); Accessible.name: text
                enabled: !dialog.stale && !dialog.preview.busy && (dialog.formalMode
                    ? !dialog.baseline.subtitleError && videoChoice.currentIndex > 0
                    : !!dialog.baseline.savedSelection && dialog.baseline.savedSelection.status === "linked")
                onClicked: {
                    var started = dialog.formalMode
                        ? dialog.preview.startSubtitle(dialog.baseline, videoChoice.model[videoChoice.currentIndex].id, true)
                        : dialog.preview.start(dialog.lineId, dialog.candidateId, true)
                    if (started) stop.forceActiveFocus()
                }
            }
            Button { id: stop; objectName: "stopDialoguePreview"; text: qsTr("停止预览"); Accessible.name: text; enabled: dialog.preview.busy; onClicked: dialog.preview.cancel() }
            Button { objectName: "closeDialoguePreview"; text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
        }
    }
}
