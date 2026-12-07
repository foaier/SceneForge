import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "dialogueMediaCheckDialog"
    required property var projects
    required property var checker
    property string lineId: ""
    property string candidateId: ""
    property var baseline: ({})
    property var loadedReport: ({})
    property bool stale: false
    title: qsTr("对白与画面／字幕对照")
    modal: true; focus: true
    parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(850, parent.width - 32); height: Math.min(760, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function showCheck(line, candidate) {
        if (checker.busy) return
        lineId = line; candidateId = candidate; refresh(); open()
    }
    function refresh() {
        checker.reset(); loadedReport = ({}); baseline = checker.context(lineId, candidateId)
        video.model = [{ id: "", sourceName: qsTr("选择目标镜头的视频…") }].concat((baseline.references || []).filter(x => x.mediaType === "video"))
        subtitle.model = [{ id: "", sourceName: qsTr("本次不检查字幕") }].concat((baseline.references || []).filter(x => x.mediaType === "subtitle"))
        video.currentIndex = 0; subtitle.currentIndex = 0; subtitleScope.checked = false; stale = false
        var saved = baseline.savedSelection ? baseline.savedSelection.link : ({})
        if (saved) {
            for (var i = 1; i < video.model.length; ++i) if (video.model[i].id === saved.videoAssetId) video.currentIndex = i
            for (var j = 1; j < subtitle.model.length; ++j) if (subtitle.model[j].id === saved.subtitleAssetId) subtitle.currentIndex = j
        }
    }
    function invalidateSelection() { checker.reset(); loadedReport = ({}) }
    function invalidateContext() {
        if (!opened) return
        stale = true; subtitleScope.checked = false; checker.reset()
    }
    onClosed: checker.reset()
    Connections {
        target: dialog.projects
        function onDraftChanged() { dialog.invalidateContext() }
        function onProjectChanged() { dialog.invalidateContext() }
        function onEpisodeChanged() { dialog.invalidateContext() }
    }
    Connections {
        target: dialog.checker
        function onSelectionSaved() { if (dialog.opened) dialog.refresh() }
        function onChanged() {
            var next = dialog.checker.report
            if (JSON.stringify(next) !== JSON.stringify(dialog.loadedReport)) {
                dialog.loadedReport = next
                cue.model = [{ index: -1, label: qsTr("明确选择与本句对照的字幕段…") }].concat(next.cues || [])
                cue.currentIndex = 0
                if (dialog.checker.comparison.cue) {
                    for (var i = 1; i < cue.model.length; ++i)
                        if (cue.model[i].index === dialog.checker.comparison.cue.index) cue.currentIndex = i
                }
            }
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    DialoguePreviewDialog { id: preview; projects: dialog.projects; preview: dialoguePreviewController }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("台词（%1）：%2\n目标镜头：%3").arg(dialog.baseline.line ? dialog.baseline.line.language : "")
                        .arg(dialog.baseline.line ? dialog.baseline.line.text : "").arg(dialog.baseline.shotTitle || qsTr("尚未设置"))
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
                    text: qsTr("选择已关联到目标镜头的实际文件。录音位置和字幕零秒均相对于所选视频第一帧。检查结果关闭后清除；明确保存的关联可在重开作品后继续使用，不改变字幕、录音或视频原件。")
                }
                Label {
                    objectName: "savedDialogueMediaLink"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    color: dialog.baseline.savedSelection && dialog.baseline.savedSelection.status === "needs_review" ? "#D8B575" : "#A5A8AE"
                    text: {
                        var saved = dialog.baseline.savedSelection || ({})
                        var link = saved.link || ({})
                        return (saved.message || "") + (link.confirmedAt ? qsTr("\n关联确认时间（UTC）：%1").arg(link.confirmedAt) : "")
                            + (link.cue && link.cue.text ? qsTr("\n已保存字幕段：%1").arg(link.cue.text) : "")
                    }
                }
                Flow {
                    Layout.fillWidth: true; spacing: 6
                    Button {
                        objectName: "openDialoguePreview"; text: qsTr("音画共同预览…"); Accessible.name: text
                        enabled: !dialog.stale && !dialog.checker.busy && !dialoguePreviewController.busy && !!dialog.baseline.savedSelection && dialog.baseline.savedSelection.status === "linked"
                        onClicked: preview.showPreview(dialog.lineId, dialog.candidateId)
                    }
                    Button {
                        objectName: "recheckSavedDialogueMedia"; text: qsTr("重新检查已保存关联"); Accessible.name: text
                        enabled: !dialog.stale && !dialog.checker.busy && !!dialog.baseline.savedSelection && dialog.baseline.savedSelection.status === "linked"
                        onClicked: dialog.checker.recheckSaved(dialog.lineId, dialog.candidateId)
                    }
                    Button {
                        objectName: "removeSavedDialogueMedia"; text: qsTr("移除已保存关联"); Accessible.name: text
                        enabled: !dialog.stale && !dialog.checker.busy && !!dialog.baseline.savedSelection && !!dialog.baseline.savedSelection.link.confirmedAt
                        onClicked: dialog.checker.removeSaved(dialog.lineId, dialog.candidateId, dialog.baseline.savedSelection.link, true)
                    }
                }
                Label { Layout.fillWidth: true; visible: !dialog.baseline.shotId; wrapMode: Text.Wrap; color: "#D8B575"; text: qsTr("请先返回录音候选，设置目标镜头及画面开始位置；再在镜头素材中导入视频和可选字幕。") }
                Label { Layout.fillWidth: true; visible: dialog.stale; wrapMode: Text.Wrap; color: "#D8B575"; text: qsTr("作品内容已变化，请先刷新素材并重新确认语言和时间位置。") }
                Label { Layout.fillWidth: true; visible: !!dialog.baseline.candidate && !!dialog.baseline.candidate.stale; wrapMode: Text.Wrap; color: "#D8B575"; text: qsTr("此录音的台词或声音设定快照可能过期，请对照原录音试听。时间检查不会确认它仍符合当前台词。") }
                ComboBox {
                    id: video; objectName: "mediaCheckVideo"; Layout.fillWidth: true; textRole: "sourceName"; enabled: !dialog.checker.busy
                    Accessible.name: qsTr("本次对照的视频"); onActivated: { subtitleScope.checked = false; dialog.invalidateSelection() }
                }
                ComboBox {
                    id: subtitle; objectName: "mediaCheckSubtitle"; Layout.fillWidth: true; textRole: "sourceName"; enabled: !dialog.checker.busy
                    Accessible.name: qsTr("本次对照的字幕文件"); onActivated: { subtitleScope.checked = false; dialog.invalidateSelection() }
                }
                CheckBox {
                    id: subtitleScope; objectName: "mediaCheckSubtitleScope"; Layout.fillWidth: true
                    enabled: !dialog.checker.busy; visible: subtitle.currentIndex > 0
                    text: qsTr("确认字幕为当前台词语言，且零秒对应所选视频第一帧")
                    Accessible.name: text
                    contentItem: Label { leftPadding: subtitleScope.indicator.width + 8; text: subtitleScope.text; wrapMode: Text.Wrap; verticalAlignment: Text.AlignVCenter }
                    onToggled: dialog.invalidateSelection()
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("当前检查范围：视频不超过 2 GiB、解码尺寸不超过 4096×4096、最多 30 万帧；字幕为不超过 4 MiB 的纯文本 UTF-8 SRT／WebVTT。包含样式、定位或时间映射的字幕会提示暂不支持。") }
                Button {
                    objectName: "startDialogueMediaCheck"; text: qsTr("读取原件并检查时间")
                    Accessible.name: text
                    enabled: !dialog.stale && !dialog.checker.busy && video.currentIndex > 0 && (subtitle.currentIndex === 0 || subtitleScope.checked)
                    onClicked: dialog.checker.start(dialog.lineId, dialog.candidateId, video.model[video.currentIndex].id,
                        subtitle.model[subtitle.currentIndex].id, subtitleScope.checked)
                }
                Label {
                    objectName: "mediaCheckSummary"; visible: !!dialog.loadedReport.checkedAt
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: visible ? qsTr("%1\n已解码 %2 帧，画面范围 0–%3 秒；录音位置 %4–%5 秒。\n检查时刻（UTC）：%6")
                        .arg(dialog.loadedReport.videoName).arg(dialog.loadedReport.frameCount)
                        .arg((dialog.loadedReport.videoDurationTicks / 10000000).toFixed(3))
                        .arg((dialog.loadedReport.audioStartTicks / 10000000).toFixed(3))
                        .arg((dialog.loadedReport.audioEndTicks / 10000000).toFixed(3)).arg(dialog.loadedReport.checkedAt) : ""
                }
                Repeater {
                    model: dialog.loadedReport.findings || []
                    delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"; text: modelData.message; textFormat: Text.PlainText }
                }
                ComboBox {
                    id: cue; objectName: "mediaCheckCue"; Layout.fillWidth: true; textRole: "label"
                    visible: !!dialog.loadedReport.subtitleAssetId; Accessible.name: qsTr("本句对照的字幕段")
                    onActivated: dialog.checker.compareSubtitle(-1, false)
                }
                Button {
                    objectName: "compareDialogueSubtitle"; visible: cue.visible; text: qsTr("对照所选字幕段")
                    Accessible.name: text
                    enabled: cue.currentIndex > 0 && !dialog.checker.busy
                    onClicked: dialog.checker.compareSubtitle(cue.model[cue.currentIndex].index, true)
                }
                Label {
                    Layout.fillWidth: true; visible: !!dialog.checker.comparison.cue; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: visible ? qsTr("字幕：%1\n相对录音起点偏移 %2 毫秒，终点偏移 %3 毫秒。")
                        .arg(dialog.checker.comparison.cue.text).arg(dialog.checker.comparison.startOffsetMilliseconds.toFixed(3))
                        .arg(dialog.checker.comparison.endOffsetMilliseconds.toFixed(3)) : ""
                }
                Repeater {
                    model: dialog.checker.comparison.findings || []
                    delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"; text: modelData.message; textFormat: Text.PlainText }
                }
                Button {
                    objectName: "saveDialogueMediaLink"; text: qsTr("确认所选关系，复核原件并保存"); Accessible.name: text
                    enabled: !dialog.stale && !dialog.checker.busy && !!dialog.loadedReport.checkedAt
                        && (!dialog.loadedReport.subtitleAssetId || !!dialog.checker.comparison.cue)
                    onClicked: dialog.checker.saveSelection(true)
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
                    text: qsTr("时间范围对照不等于音画同步、口型或听感通过。本次不识别录音实际台词，也不自动认定字幕关联；字幕分句、角色、可读性和实际听感仍需人工检查。文件在外部修改后，请重新读取检查。")
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.checker.message; Accessible.name: text; color: "#D8B575" }
        RowLayout {
            Button { objectName: "refreshDialogueMediaCheck"; text: qsTr("刷新素材"); Accessible.name: text; enabled: !dialog.checker.busy; onClicked: dialog.refresh() }
            Button { objectName: "cancelDialogueMediaCheck"; text: qsTr("取消检查"); Accessible.name: text; enabled: dialog.checker.busy; onClicked: dialog.checker.cancel() }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
}
