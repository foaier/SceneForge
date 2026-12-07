import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "dialogueMediaBatchDialog"
    required property var projects
    required property var checker
    signal inspectLine(string lineId)
    property var rowModel: []
    property string selectedRowId: ""
    property bool updatingRows: false
    property var selected: list.currentIndex >= 0 && list.currentIndex < rowModel.length ? rowModel[list.currentIndex] : ({})
    title: qsTr("按语言检查整集录音与媒体")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(900, parent.width - 32); height: Math.min(820, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function showBatch(initialLanguage) {
        if (checker.busy) return
        checker.reset()
        var choices = []
        for (var line of projects.dialogueLines)
            if (!choices.some(x => x.toLowerCase() === line.language.toLowerCase())) choices.push(line.language)
        for (var track of projects.subtitleTracks)
            if (!choices.some(x => x.toLowerCase() === track.language.toLowerCase())) choices.push(track.language)
        language.model = choices; language.currentIndex = Math.max(0, choices.indexOf(initialLanguage))
        mode.currentIndex = 0; list.currentIndex = -1; open(); language.forceActiveFocus()
    }
    function stateLabel(state) {
        return ({pending: qsTr("待读取"), checking: qsTr("读取中"), checked: qsTr("已读取"),
            missing_audio: qsTr("未采用录音"), unlinked: qsTr("未关联"), needs_review: qsTr("关联待复核"),
            missing_subtitle: qsTr("缺少正式字幕"), missing_video: qsTr("未选视频"),
            input_error: qsTr("条件不足"), failed: qsTr("读取失败"), source_changed: qsTr("原件变化"),
            cancelled: qsTr("已取消"), not_checked: qsTr("未检查")})[state] || ""
    }
    function seconds(ticks) { return (Number(ticks) / 10000000).toFixed(3) }
    function db(value) { return value === null || value === undefined ? qsTr("无信号（−∞）") : Number(value).toFixed(2) + " dBFS" }
    function rowIdentity(row) { return row.rowId || row.lineId }
    function updateRows() {
        var next = checker.rows
        var index = next.findIndex(x => rowIdentity(x) === selectedRowId)
        if (index < 0 && next.length) index = 0
        // 同一对白可能有多个字幕段，按条目身份恢复选择，不能只用对白身份。
        updatingRows = true; rowModel = next; list.currentIndex = index; updatingRows = false
        selectedRowId = index >= 0 ? rowIdentity(next[index]) : ""
    }
    onClosed: checker.reset()
    Connections { target: dialog.checker; function onChanged() { dialog.updateRows() } }
    Connections {
        target: dialog.projects
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() { if (dialog.visible) dialog.close() }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            ComboBox {
                id: mode; objectName: "mediaBatchMode"; Layout.preferredWidth: 230; Layout.minimumWidth: 150
                model: [qsTr("画面与文件字幕时间"), qsTr("录音信号（无需画面）"), qsTr("正式字幕与画面时间")]
                Accessible.name: qsTr("整集检查类型"); enabled: !dialog.checker.busy
                onActivated: { dialog.checker.reset(); list.currentIndex = -1 }
            }
            ComboBox {
                id: language; objectName: "mediaBatchLanguage"; Layout.fillWidth: true
                Accessible.name: qsTr("整集媒体检查语言"); enabled: !dialog.checker.busy
                onActivated: { dialog.checker.reset(); list.currentIndex = -1 }
            }
            Button {
                objectName: "prepareMediaBatch"; text: qsTr("生成清单"); Accessible.name: text
                enabled: !dialog.checker.busy && language.currentIndex >= 0
                onClicked: {
                    if (mode.currentIndex === 2) dialog.checker.prepareSubtitles(language.currentText)
                    else dialog.checker.prepare(language.currentText, mode.currentIndex === 1)
                    list.currentIndex = dialog.checker.rows.length ? 0 : -1
                }
            }
        }
        Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
            text: mode.currentIndex === 2
                ? qsTr("按本语言列出正式字幕段及缺少字幕的对白。在条目详情选择镜头视频后，同镜头的字幕段共用本次选择。只核对当前字幕文字和实际录音／画面时间，不读取字幕文件、不修改确认或关联，也不识别口型。") : mode.currentIndex === 1
                ? qsTr("逐句测量已采用的源录音片段，无需视频或字幕。不应用混音增益／静音。RMS 低于 −50 dBFS、至少 1 秒不高于 −60 dBFS、满幅或超幅会提示试听；静音或满幅可能有意存在。未检查 LUFS、真峰值、台词辨识度或音画同步。")
                : qsTr("读取本语言已采用录音及已确认的视频／字幕段。只核对文件与时间，不播放音画、不识别台词或口型；声音授权和听感仍需另外检查。")
        }
        Label {
            objectName: "mediaBatchSummary"; Layout.fillWidth: true; wrapMode: Text.Wrap
            text: qsTr("共 %1 项 · 待读取 %2 · 已读取 %3 · 条件不足 %4 · 失败 %5 · 取消／未检查 %6 · 提示 %7")
                .arg(dialog.checker.summary.itemCount).arg(dialog.checker.summary.readyCount).arg(dialog.checker.summary.checkedCount)
                .arg(dialog.checker.summary.unavailableCount).arg(dialog.checker.summary.failedCount)
                .arg(dialog.checker.summary.uncheckedCount).arg(dialog.checker.summary.findingCount)
        }
        ListView {
            id: list; objectName: "mediaBatchRows"; Layout.fillWidth: true; Layout.fillHeight: true
            Layout.minimumHeight: 68; Layout.preferredHeight: 180; clip: true
            model: dialog.rowModel; currentIndex: -1; activeFocusOnTab: true
            Accessible.name: qsTr("逐句媒体检查清单，使用上下方向键选择")
            Accessible.role: Accessible.List
            Accessible.description: dialog.selected.text || ""
            boundsBehavior: Flickable.StopAtBounds; ScrollBar.vertical: ScrollBar {}
            onCurrentIndexChanged: {
                if (dialog.updatingRows) return
                dialog.selectedRowId = currentIndex >= 0 && currentIndex < dialog.rowModel.length ? dialog.rowIdentity(dialog.rowModel[currentIndex]) : ""
                if (details && details.contentItem) details.contentItem.contentY = 0
            }
            delegate: ItemDelegate {
                id: rowDelegate
                required property var modelData
                required property int index
                width: list.width - 14; height: 48
                highlighted: list.currentIndex === index; activeFocusOnTab: false
                text: dialog.stateLabel(modelData.state) + " · " + (dialog.checker.summary.formalSubtitles && modelData.savedCue
                    ? modelData.savedCue.startMilliseconds + "–" + modelData.savedCue.endMilliseconds + qsTr(" 毫秒 · ") + modelData.savedCue.text : modelData.text)
                Accessible.name: text
                background: Rectangle {
                    objectName: "mediaBatchRowBackground_" + rowDelegate.index
                    color: rowDelegate.highlighted ? "#3A3D42" : rowDelegate.hovered ? "#303338" : "#222428"
                    border.color: rowDelegate.highlighted ? "#C49A57" : "#3A3D42"
                    border.width: rowDelegate.highlighted && list.activeFocus ? 2 : 1; radius: 4
                }
                contentItem: Label { color: "#ECEDEF"; text: rowDelegate.text; elide: Text.ElideRight; textFormat: Text.PlainText; verticalAlignment: Text.AlignVCenter }
                onClicked: { list.currentIndex = index; list.forceActiveFocus() }
            }
        }
        ScrollView {
            id: details; objectName: "mediaBatchDetails"; Layout.fillWidth: true; Layout.fillHeight: true
            Layout.minimumHeight: 90; Layout.preferredHeight: 270; contentWidth: availableWidth; clip: true; activeFocusOnTab: true
            Accessible.name: qsTr("所选对白的文件与检查详情")
            ColumnLayout {
                width: details.availableWidth; spacing: 8
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.selected.text || qsTr("生成清单后，选择一句查看待检查文件和结果。") }
                ComboBox {
                    id: formalVideo; objectName: "mediaBatchSubtitleVideo"; Layout.fillWidth: true
                    visible: dialog.checker.summary.formalSubtitles && !!dialog.selected.savedCue
                    enabled: dialog.checker.prepared && !dialog.checker.busy && !!dialog.selected.canSelectVideo
                    model: [{id: "", sourceName: qsTr("请选择本镜头视频（应用于同镜头全部字幕段）")}].concat(dialog.selected.videoChoices || [])
                    textRole: "sourceName"; Accessible.name: qsTr("正式字幕镜头视频选择：") + (dialog.selected.shotTitle || "")
                    currentIndex: Math.max(0, model.findIndex(x => x.id === (dialog.selected.selectedVideoId || "")))
                    onActivated: dialog.checker.selectSubtitleVideo(dialog.selected.rowId, model[currentIndex].id)
                    onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
                Label {
                    objectName: "mediaBatchFiles"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: !dialog.selected.lineId ? "" : dialog.checker.summary.signalOnly
                        ? qsTr("录音：%1\n视频和字幕：本模式不读取")
                            .arg(dialog.selected.audioName ? dialog.selected.audioName + " · " + dialog.selected.audioFileName : qsTr("未采用"))
                        : qsTr("录音：%1\n镜头：%2\n视频：%3\n字幕：%4")
                        .arg(dialog.selected.audioName ? dialog.selected.audioName + " · " + dialog.selected.audioFileName : qsTr("未采用")).arg(dialog.selected.shotTitle || qsTr("未指定"))
                        .arg(dialog.selected.videoName || qsTr("未关联")).arg(dialog.selected.subtitleName || (dialog.checker.summary.formalSubtitles ? qsTr("缺少正式字幕") : qsTr("未关联，不检查字幕")))
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"; text: dialog.selected.message || "" }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"
                    visible: !!dialog.selected.staleAudio; text: qsTr("录音对应的台词、源文或声音要求可能过期，请另行对照试听。")
                }
                Label {
                    objectName: "mediaBatchTiming"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: {
                        var r = dialog.selected.report
                        return r ? qsTr("录音：%1–%2 秒；画面：%3 秒（%4 帧）\n本句读取时间（UTC）：%5")
                            .arg(dialog.seconds(r.audioStartTicks)).arg(dialog.seconds(r.audioEndTicks)).arg(dialog.seconds(r.videoDurationTicks)).arg(r.frameCount).arg(r.checkedAt) : ""
                    }
                }
                TextArea {
                    objectName: "mediaBatchSignal"; Layout.fillWidth: true; visible: !!dialog.selected.signalReport
                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                    Accessible.name: qsTr("所选对白源片段信号测量"); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                    text: {
                        var r = dialog.selected.signalReport
                        if (!r) return ""
                        var lines = [qsTr("原录音范围：%1–%2 秒；%3 Hz\n检查时间（UTC）：%4")
                            .arg((r.firstFrame / r.sampleRate).toFixed(3)).arg((r.endFrame / r.sampleRate).toFixed(3)).arg(r.sampleRate).arg(r.checkedAt)]
                        for (var c of r.channels) {
                            lines.push(qsTr("%1：峰值 %2；RMS %3\n满幅 %4 个采样，其中超过 ±1 %5 个；低电平 %6%\n最长低电平区间：%7")
                                .arg(c.label).arg(dialog.db(c.peakDbfs)).arg(dialog.db(c.rmsDbfs))
                                .arg(c.fullScaleSamples).arg(c.overScaleSamples).arg((100 * c.quietFrames / r.frameCount).toFixed(1))
                                .arg(c.longestQuietFrames > 0 ? (c.longestQuietStartFrame / r.sampleRate).toFixed(3) + "–"
                                    + ((c.longestQuietStartFrame + c.longestQuietFrames) / r.sampleRate).toFixed(3) + qsTr(" 秒（原录音坐标）") : qsTr("无")))
                        }
                        return lines.join("\n\n")
                    }
                }
                Label {
                    objectName: "mediaBatchSubtitleComparison"
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    visible: !dialog.checker.summary.signalOnly
                    text: {
                        var c = dialog.selected.comparison
                        return c && c.cue ? (dialog.checker.summary.formalSubtitles ? qsTr("正式字幕当前修订：%1\n起点偏移 %2 毫秒；终点偏移 %3 毫秒（字幕减录音）")
                            : qsTr("已确认字幕：%1\n起点偏移 %2 毫秒；终点偏移 %3 毫秒（字幕减录音）"))
                            .arg(c.cue.text).arg(c.startOffsetMilliseconds).arg(c.endOffsetMilliseconds)
                            : dialog.selected.savedCue && dialog.selected.savedCue.text ? (dialog.checker.summary.formalSubtitles
                                ? qsTr("将核对正式字幕当前修订：%1\n范围：%2–%3 秒") : qsTr("将核对已确认字幕：%1\n范围：%2–%3 秒"))
                                .arg(dialog.selected.savedCue.text).arg(dialog.selected.savedCue.startMilliseconds / 1000).arg(dialog.selected.savedCue.endMilliseconds / 1000) : ""
                    }
                }
                Repeater {
                    model: dialog.selected.findings || []
                    delegate: Label {
                        required property var modelData
                        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"; text: "• " + modelData.message
                    }
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#A5A8AE"; text: dialog.checker.message }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Button {
                objectName: "startMediaBatch"; text: qsTr("确认清单并开始"); Accessible.name: text
                enabled: dialog.checker.prepared && !dialog.checker.busy && dialog.checker.summary.readyCount > 0
                onClicked: { if (dialog.checker.start(true)) stop.forceActiveFocus() }
            }
            Button {
                id: stop; objectName: "cancelMediaBatch"; text: qsTr("取消检查"); Accessible.name: text
                enabled: dialog.checker.busy; onClicked: dialog.checker.cancel()
            }
            Button {
                objectName: "inspectMediaBatchLine"; text: qsTr("查看本句录音"); Accessible.name: text
                enabled: !dialog.checker.busy && !!dialog.selected.lineId && dialog.selected.lineAvailable !== false
                onClicked: { var lineId = dialog.selected.lineId; dialog.close(); dialog.inspectLine(lineId) }
            }
            Button { objectName: "closeMediaBatch"; text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
        }
    }
}
