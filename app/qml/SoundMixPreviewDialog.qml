import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "soundMixPreviewDialog"
    required property var projects
    required property var preview
    property var baseline: ({})
    property real firstSeconds: 0
    property real endSeconds: -1
    property bool stale: false
    property var subtitlePlan: ({})
    title: qsTr("混音与镜头画面共同预览")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(960, parent.width - 32); height: Math.min(840, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; padding: 12; font.pixelSize: 18; color: "#ECEDEF"; background: Rectangle { color: "#27292D" } }
    function showPreview(plan, first, last) {
        if (preview.busy) return
        preview.reset(); baseline = preview.context(plan); firstSeconds = first; endSeconds = last; stale = false
        video.model = [{id: "", sourceName: qsTr("请选择该镜头的视频")}].concat(baseline.videos || [])
        video.currentIndex = 0; origin.checked = false
        subtitles.model = [{id: "", label: qsTr("不显示字幕")}].concat((baseline.subtitleTracks || []).map(function(track) {
            return {id: track.id, label: track.language + " · " + track.coordinateLabel + qsTr(" · %1 段").arg(track.segments.length)}
        }))
        subtitles.currentIndex = 0; updateSubtitles(); open()
    }
    function selectedTrackId() { return subtitles.currentIndex > 0 ? subtitles.model[subtitles.currentIndex].id : "" }
    function updateSubtitles() { subtitlePlan = preview.subtitleSelection(baseline, selectedTrackId(), firstSeconds, endSeconds) }
    function invalidate() { if (visible) { stale = true; preview.reset() } }
    onClosed: preview.reset()
    Connections {
        target: dialog.preview
        function onChanged() {
            if (dialog.visible && dialog.preview.status === "playing")
                Qt.callLater(function() { FocusNavigation.reveal(pictureArea) })
        }
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { dialog.invalidate() }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close()
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; objectName: "mixPreviewScroll"; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("镜头：%1 · 语言：%2\n预览区间：%3–%4 秒，相对于本镜头声音零秒")
                        .arg(dialog.baseline.shotTitle || "").arg(dialog.baseline.plan ? dialog.baseline.plan.language : "")
                        .arg(dialog.firstSeconds).arg(dialog.endSeconds < 0 && dialog.baseline.plan ? dialog.baseline.plan.durationFrames / 48000 : dialog.endSeconds)
                }
                ComboBox {
                    id: video; objectName: "mixPreviewVideo"; Layout.fillWidth: true; textRole: "sourceName"
                    Accessible.name: qsTr("混音对应的实际视频"); enabled: !dialog.preview.busy && !dialog.stale
                    onActivated: { origin.checked = false; dialog.preview.reset() }
                }
                CheckBox {
                    id: origin; objectName: "mixPreviewOrigin"; Layout.fillWidth: true
                    text: qsTr("我确认该视频的首帧对应本镜头声音的零秒位置"); Accessible.name: text
                    enabled: !dialog.preview.busy && !dialog.stale && video.currentIndex > 0
                    contentItem: Label { text: origin.text; wrapMode: Text.Wrap; leftPadding: origin.indicator.width + origin.spacing; color: origin.enabled ? "#ECEDEF" : "#A5A8AE" }
                    onToggled: dialog.preview.reset()
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"
                    text: dialog.stale ? qsTr("内容已变化，请返回重新检查范围后再预览。")
                        : !dialog.baseline.plan ? qsTr("当前范围无效，请返回选择单镜头并重新检查。")
                        : (dialog.baseline.videos || []).length === 0 ? qsTr("该镜头没有视频，请先在镜头素材中导入或关联视频。")
                        : qsTr("仅播放下列声音，不混入视频原声或上层背景声。可选择同语言、同镜头的正式字幕轨进行对照，不生成口型。声音位置来自已保存的镜头安排，画面不足处显示缺帧。")
                }
                ComboBox {
                    id: subtitles; objectName: "mixPreviewSubtitles"; Layout.fillWidth: true; textRole: "label"
                    Accessible.name: qsTr("混音预览字幕轨"); enabled: !dialog.preview.busy && !dialog.stale
                    onActivated: { dialog.preview.reset(); dialog.updateSubtitles() }
                }
                Label {
                    objectName: "mixSubtitleSummary"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: !dialog.subtitlePlan.ready ? (dialog.subtitlePlan.error || "") : !dialog.subtitlePlan.selected
                        ? qsTr("默认不显示字幕；仅列出同语言、同镜头的正式字幕轨。")
                        : qsTr("选区涉及 %1 段字幕，其中 %2 段仅部分位于选区；另有 %3 段在选区外，%4 条选区内对白无对应字幕。字幕按保存时间对照，重叠段同时显示；这些统计不表示内容、口型或设备延迟已通过检查。")
                            .arg((dialog.subtitlePlan.segments || []).length).arg(dialog.subtitlePlan.clippedSegments)
                            .arg(dialog.subtitlePlan.outsideSegments).arg(dialog.subtitlePlan.missingDialogueSubtitles)
                    Accessible.name: text
                }
                ScrollView {
                    id: subtitleWarnings; Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(140, subtitleWarningsText.implicitHeight)
                    visible: (dialog.subtitlePlan.issues || []).length > 0; contentWidth: availableWidth; clip: true
                    Label {
                        id: subtitleWarningsText; objectName: "mixSubtitleWarnings"; width: subtitleWarnings.availableWidth
                        wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"
                        text: (dialog.subtitlePlan.issues || []).map(x => x.title + "：" + x.detail).join("\n")
                        Accessible.name: text
                    }
                }
                Repeater {
                    model: dialog.baseline.plan ? dialog.baseline.plan.sources : []
                    Label {
                        required property var modelData
                        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: qsTr("%1 · %2 秒开始 · 音量 ×%3%4").arg(modelData.title).arg(modelData.startMilliseconds / 1000)
                            .arg(modelData.gain).arg(modelData.duckForDialogue ? qsTr(" · 避让对白") : "")
                    }
                }
                Repeater {
                    model: dialog.baseline.plan ? dialog.baseline.plan.issues : []
                    Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"; text: modelData.title + "：" + modelData.detail }
                }
                Rectangle {
                    id: pictureArea; objectName: "soundMixPictureArea"
                    Layout.fillWidth: true; Layout.preferredHeight: Math.max(180, Math.min(360, width * 9 / 16)); color: "#111214"; border.color: "#3A3D42"
                    Image {
                        objectName: "soundMixPreviewImage"; anchors.fill: parent; anchors.margins: 1
                        fillMode: Image.PreserveAspectFit; cache: false; asynchronous: false
                        source: dialog.preview.frameAvailable ? "image://sound-mix-preview/" + dialog.preview.frameRevision : ""
                        Accessible.role: Accessible.Graphic; Accessible.name: qsTr("与混音位置对应的镜头画面")
                    }
                    Label {
                        anchors.centerIn: parent; width: parent.width - 32; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                        visible: !dialog.preview.frameAvailable; color: "#A5A8AE"
                        text: dialog.preview.frameGap ? qsTr("当前声音位置没有视频帧") : dialog.preview.busy ? qsTr("正在准备或停止预览…") : qsTr("选择视频并确认起点后开始预览")
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; anchors.margins: 12
                        height: Math.min(parent.height * 0.5, activeSubtitleText.implicitHeight + 16)
                        color: "#D9111214"; radius: 4
                        visible: dialog.preview.activeSubtitles.length > 0
                        ScrollView {
                            id: activeScroll; anchors.fill: parent; anchors.margins: 8; contentWidth: availableWidth; clip: true
                            Label {
                                id: activeSubtitleText; objectName: "soundMixActiveSubtitles"; width: activeScroll.availableWidth
                                wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#ECEDEF"; font.pixelSize: 17
                                text: dialog.preview.activeSubtitles.length === 0 ? ""
                                    : qsTr("字幕对照 · 当前 %1 段（可滚动）\n").arg(dialog.preview.activeSubtitles.length)
                                        + dialog.preview.activeSubtitles.map(x => x.speaker + "：" + x.text
                                            + (!x.audioInRange ? qsTr("〔本选区未混入对应录音〕") : "")).join("\n")
                                Accessible.name: text
                            }
                        }
                    }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("当前位置：%1 秒").arg(dialog.preview.positionSeconds.toFixed(3)) }
                Label {
                    objectName: "soundMixPictureReport"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    visible: !!dialog.preview.report.playbackCompleted
                    text: visible ? qsTr("实际视频时长 %1 秒；声音采样峰值 %2，RMS %3，饱和样本 %4，多轨重叠 %5 秒。%6%7%8\n统计不代表 LUFS／真峰值或对白清晰度；画面为缩略预览，听感和实际设备延迟需人工复核。")
                        .arg(dialog.preview.report.videoDurationSeconds).arg(Number(dialog.preview.report.peak).toFixed(3))
                        .arg(Number(dialog.preview.report.rms).toFixed(3)).arg(dialog.preview.report.clippedSamples)
                        .arg(dialog.preview.report.overlapMilliseconds / 1000)
                        .arg(dialog.preview.report.extendsBeyondVideo ? qsTr("所选声音超出实际视频范围。") : "")
                        .arg(dialog.preview.report.videoDiscontinuities ? qsTr("视频存在时间间隙或重叠，请复核。") : "")
                        .arg(dialog.preview.report.silent ? qsTr("混音为静音。") : dialog.preview.report.clippedSamples ? qsTr("输出发生截断，请降低音量。") : "") : ""
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: dialog.preview.status === "failed" ? "#EF9A9A" : "#A5A8AE"; text: dialog.preview.message; Accessible.name: text }
            }
        }
        Flow {
            Layout.fillWidth: true; spacing: 8
            Button {
                objectName: "startSoundMixPreview"; text: qsTr("确认范围并播放"); Accessible.name: text
                enabled: !dialog.stale && !!dialog.baseline.plan && !!dialog.subtitlePlan.ready && !dialog.preview.busy && video.currentIndex > 0 && origin.checked
                onClicked: {
                    if (dialog.preview.start(dialog.baseline, video.model[video.currentIndex].id, origin.checked, dialog.firstSeconds, dialog.endSeconds, dialog.selectedTrackId())) {
                        stop.forceActiveFocus(); Qt.callLater(function() { FocusNavigation.reveal(pictureArea) })
                    }
                }
            }
            Button { id: stop; objectName: "stopSoundMixPreview"; text: qsTr("停止预览"); Accessible.name: text; enabled: dialog.preview.busy; onClicked: dialog.preview.cancel() }
            Button { objectName: "closeSoundMixPreview"; text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
        }
    }
}
