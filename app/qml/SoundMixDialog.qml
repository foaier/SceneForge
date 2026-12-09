import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "soundMixDialog"
    required property var projects
    required property var audio
    required property var picturePreview
    property var plan: ({})
    property string localError: ""
    title: qsTr("混合试听与检查")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(820, parent.width - 32); height: Math.min(730, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"; palette.placeholderText: "#A5A8AE"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; padding: 12; font.pixelSize: 18; color: "#ECEDEF" }
    function showMix() {
        language.text = "中文"
        var choices = [{label: qsTr("本集全部"), sceneId: "", shotId: ""}]
        for (var s of projects.scenes) {
            choices.push({label: qsTr("场次：") + s.title, sceneId: s.id, shotId: ""})
            for (var shot of projects.shots) if (shot.sceneId === s.id) choices.push({label: "    " + shot.title, sceneId: s.id, shotId: shot.id})
        }
        scope.model = choices; scope.currentIndex = 0; fullRange.checked = true; start.text = "0"; end.text = ""
        invalidatePlan(); open()
    }
    function invalidatePlan() { plan = ({}); localError = ""; audio.clearMixReport() }
    function rangeChanged() { localError = ""; audio.clearMixReport() }
    function inspect() {
        localError = ""; audio.clearMixReport()
        var value = scope.model[scope.currentIndex]
        plan = projects.soundMixSnapshot(language.text, value.sceneId, value.shotId)
        if (!plan.episodeId) plan = {ready: false, sources: [], issues: [{level: "error", title: qsTr("范围未就绪"), detail: qsTr("请填写语言并确认所选场次／镜头仍存在。")}]}
    }
    function preview() {
        localError = ""
        if (fullRange.checked) { audio.previewMix(plan); return }
        var first = Number(start.text), last = Number(end.text)
        if (!start.text.trim().length || !end.text.trim().length || !isFinite(first) || !isFinite(last) || first < 0 || last <= first) {
            localError = qsTr("请填写有效的试听起止秒数，终点必须晚于起点。"); return
        }
        audio.previewMix(plan, first, last)
    }
    function showPicture() {
        localError = ""
        var first = fullRange.checked ? 0 : Number(start.text)
        var last = fullRange.checked ? -1 : Number(end.text)
        if (!fullRange.checked && (!start.text.trim().length || !end.text.trim().length || !isFinite(first) || !isFinite(last) || first < 0 || last <= first)) {
            localError = qsTr("请填写有效的预览起止秒数。"); return
        }
        picture.showPreview(plan, first, last)
    }
    onClosed: audio.cancel()
    SoundMixPreviewDialog { id: picture; projects: dialog.projects; preview: dialog.picturePreview }
    Connections {
        target: dialog.projects
        function onDraftChanged() { dialog.invalidatePlan() }
        function onEpisodeChanged() { dialog.invalidatePlan() }
        function onProjectChanged() { dialog.invalidatePlan() }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"; text: qsTr("按分镜计划位置试听声音。单镜头可选择实际视频共同预览；本集／场次尚未连接实际剪辑时间线。选择场次／镜头时只听该范围及子项，上层声音不计入；若需全部背景音请选择本集。") }
        RowLayout {
            enabled: !dialog.audio.busy
            TextField { id: language; objectName: "mixLanguage"; Layout.preferredWidth: 120; Accessible.name: qsTr("混音语言"); onTextEdited: dialog.invalidatePlan() }
            ComboBox { id: scope; objectName: "mixScope"; Layout.fillWidth: true; textRole: "label"; Accessible.name: qsTr("混音范围"); onActivated: dialog.invalidatePlan() }
            Button { objectName: "inspectSoundMix"; text: qsTr("检查范围"); onClicked: dialog.inspect() }
        }
        ScrollView {
            id: mixScroll
            objectName: "soundMixScroll"
            Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: mixScroll.availableWidth; spacing: 8
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("当前清单有 %1 个片段；音量和位置来自已保存内容。可试听全部，或指定其中的时间区间，区间外的部分不会播放。修改内容后请重新检查。").arg((dialog.plan.sources || []).length) }
                Label { visible: dialog.plan.durationMilliseconds !== undefined; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("声音计划范围：0–%1 秒。起止秒数相对于当前选择的本集／场次／镜头。单次试听最多约 186 分钟；更长内容请选择区间。").arg((dialog.plan.durationMilliseconds || 0) / 1000) }
                CheckBox { id: fullRange; objectName: "mixFullRange"; checked: true; text: qsTr("试听全部时间范围"); Accessible.name: text; enabled: !dialog.audio.busy; onToggled: dialog.rangeChanged() }
                GridLayout {
                    columns: 2; Layout.fillWidth: true; enabled: !dialog.audio.busy && !fullRange.checked
                    Label { text: qsTr("试听起点（秒）") }
                    TextField { id: start; objectName: "mixStartSeconds"; Layout.fillWidth: true; Accessible.name: qsTr("混音试听起点秒"); onTextEdited: dialog.rangeChanged() }
                    Label { text: qsTr("试听终点（秒）") }
                    TextField { id: end; objectName: "mixEndSeconds"; Layout.fillWidth: true; Accessible.name: qsTr("混音试听终点秒"); placeholderText: qsTr("填写当前范围内的终点"); onTextEdited: dialog.rangeChanged() }
                }
                Repeater {
                    model: dialog.plan.sources || []
                    Label {
                        required property var modelData
                        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: qsTr("%1 · %2 秒开始 · 音量 ×%3%4").arg(modelData.title).arg(modelData.startMilliseconds / 1000).arg(modelData.gain).arg(modelData.duckForDialogue ? qsTr(" · 避让对白") : "")
                    }
                }
                Repeater {
                    model: dialog.plan.issues || []
                    Label {
                        required property var modelData
                        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        color: modelData.level === "error" ? "#EF9A9A" : "#D8B575"
                        text: modelData.title + "：" + modelData.detail
                    }
                }
                Label {
                    objectName: "soundMixReport"; visible: dialog.audio.mixReport.durationMilliseconds !== undefined
                    Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    color: dialog.audio.mixReport.clippedSamples > 0 ? "#EF9A9A" : "#ECEDEF"
                    text: visible ? qsTr("本次混音区间 %7–%8 秒，共 %1 秒；限幅前采样峰值 %2，RMS %3；饱和样本 %4；多轨重叠 %5 秒。%6\n%9\n%10\n统计来自本次计算的完整区间，不代表已听完；不是 LUFS／真峰值或对白清晰度判定。重叠可能是有意混音，来源文件变化后需重新试听。").arg(dialog.audio.mixReport.durationMilliseconds / 1000)
                        .arg(Number(dialog.audio.mixReport.peak).toFixed(3)).arg(Number(dialog.audio.mixReport.rms).toFixed(3))
                        .arg(dialog.audio.mixReport.clippedSamples).arg(dialog.audio.mixReport.overlapMilliseconds / 1000)
                        .arg(dialog.audio.mixReport.clippedSamples > 0 ? qsTr("输出存在饱和截断，请降低音量后重新试听。")
                            : dialog.audio.mixReport.silent ? qsTr("输出为静音。") : "")
                        .arg(dialog.audio.mixReport.rangeStartMilliseconds / 1000).arg(dialog.audio.mixReport.rangeEndMilliseconds / 1000)
                        .arg(dialog.audio.mixReport.playbackCompleted ? qsTr("已完整播放并复核来源。") : qsTr("尚未完成整段播放与结束复核。"))
                        .arg(dialog.audio.mixReport.adaptiveDialoguePriority ? qsTr("对白避让已按实际对白电平侧链计算，处理了 %1 帧；对白峰值 %2。").arg(dialog.audio.mixReport.dialoguePriorityFrames).arg(Number(dialog.audio.mixReport.dialoguePeak).toFixed(3)) : qsTr("本次未启用电平侧链对白避让。")) : ""
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.localError || dialog.audio.message; Accessible.name: text; color: dialog.localError || dialog.audio.status === "failed" ? "#EF9A9A" : "#A5A8AE" }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Button { objectName: "previewSoundMix"; text: qsTr("确认范围并试听"); enabled: !!dialog.plan.ready && !dialog.audio.busy && (!fullRange.checked || !!dialog.plan.fullPreviewAvailable); onClicked: dialog.preview() }
            Button { objectName: "openSoundMixPreview"; text: qsTr("与镜头画面共同预览…"); Accessible.name: text; enabled: !!dialog.plan.ready && !!dialog.plan.shotId && !dialog.audio.busy && !dialog.picturePreview.busy && (!fullRange.checked || !!dialog.plan.fullPreviewAvailable); onClicked: dialog.showPicture() }
            Button { objectName: "stopSoundMix"; text: qsTr("停止／取消"); enabled: dialog.audio.busy; onClicked: dialog.audio.cancel() }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
}
