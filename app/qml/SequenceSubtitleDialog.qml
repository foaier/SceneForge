import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceSubtitleDialog"
    required property var projects
    property var baseline: ({})
    property var info: ({})
    property string localError: ""
    property bool stale: false
    signal saved()
    title: qsTr("字幕与剪辑关联")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(780, parent.width - 32); height: Math.min(740, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function selectedBinding() { return binding.currentIndex > 0 ? baseline.sequence.subtitleBindings[binding.currentIndex - 1] : null }
    function selectBinding() {
        var item = selectedBinding()
        track.currentIndex = item ? (info.choices || []).findIndex(function(t) { return t.id === item.trackId }) : 0
        sourceIn.text = item ? String(item.sourceInMilliseconds) : "0"
        sourceOut.text = item ? String(item.sourceOutMilliseconds) : String(trackEnd())
        start.text = item ? String(item.startSample) : "0"
    }
    function trackEnd() {
        var chosen = (info.choices || [])[track.currentIndex]; var end = 0
        if (chosen) for (var segment of chosen.segments) end = Math.max(end, segment.endMilliseconds)
        return end
    }
    function showBindings(value) {
        baseline = value; info = projects.editSequenceSubtitleInfo(value); localError = ""; stale = false
        binding.model = [qsTr("新增关联")].concat((value.sequence.subtitleBindings || []).map(function(b, i) { return qsTr("关联 %1 · 序列第 %2 秒").arg(i + 1).arg((b.startSample / 48000).toFixed(3)) }))
        track.model = (info.choices || []).map(function(t, i) { return qsTr("字幕轨 %1 · %2 · %3 段").arg(i + 1).arg(t.coordinateLabel).arg(t.segments.length) })
        binding.currentIndex = 0; selectBinding(); open()
    }
    function save() {
        if (![sourceIn.text, sourceOut.text, start.text].every(function(t) { return t.trim().length > 0 })) { localError = qsTr("请填写全部时间范围。"); return }
        var chosen = (info.choices || [])[track.currentIndex]; var item = selectedBinding()
        if (!chosen) { localError = qsTr("请先在正式字幕管理中创建同语言字幕轨。"); return }
        if (projects.bindEditSequenceSubtitles(baseline, item ? item.id : "", chosen.id, Number(sourceIn.text), Number(sourceOut.text), Number(start.text))) {
            saved(); close()
        } else localError = projects.errorMessage
    }
    onClosed: removeConfirmation.close()
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) dialog.stale = true }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close()
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ScrollView {
        id: scroll; contentWidth: availableWidth; clip: true
        ColumnLayout {
            width: scroll.availableWidth; spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("将独立字幕轨的一段明确放到当前剪辑。字幕源时间以该轨标明的零点为准；序列使用 48 kHz 采样位置（48000 表示 1 秒）。确认映射不会改写字幕、录音或自动判断口型同步。") }
            Label { text: qsTr("已有或新增关联") }
            ComboBox { id: binding; objectName: "sequenceSubtitleBinding"; Layout.fillWidth: true; Accessible.name: qsTr("选择字幕关联")
                enabled: !dialog.stale; onActivated: dialog.selectBinding() }
            Label { text: qsTr("字幕来源（仅本集同语言）") }
            ComboBox { id: track; objectName: "sequenceSubtitleTrack"; Layout.fillWidth: true; Accessible.name: qsTr("字幕来源轨")
                enabled: !dialog.stale; onActivated: { sourceIn.text = "0"; sourceOut.text = String(dialog.trackEnd()) } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("源起点毫秒（包含）") }
            TextField { id: sourceIn; objectName: "sequenceSubtitleIn"; Layout.fillWidth: true; Accessible.name: qsTr("字幕源起点毫秒"); enabled: !dialog.stale }
            Label { text: qsTr("源结束毫秒（不包含）") }
            TextField { id: sourceOut; objectName: "sequenceSubtitleOut"; Layout.fillWidth: true; Accessible.name: qsTr("字幕源结束毫秒"); enabled: !dialog.stale }
            Label { text: qsTr("放入序列的起点采样（48 kHz）") }
            TextField { id: start; objectName: "sequenceSubtitleStart"; Layout.fillWidth: true; Accessible.name: qsTr("字幕在序列的起点采样"); enabled: !dialog.stale }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E6BD74"; textFormat: Text.PlainText
                text: dialog.stale ? qsTr("内容已变化，请重新打开；本次草稿未写入。") : dialog.localError || dialog.info.error || "" }
            Repeater {
                model: dialog.info.selection ? dialog.info.selection.issues : []
                Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"; text: modelData.message }
            }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "saveSequenceSubtitleBinding"; text: qsTr("确认当前修订与映射"); enabled: !dialog.stale && !dialog.projects.audioIoBusy; onClicked: dialog.save() }
        Button { objectName: "removeSequenceSubtitleBinding"; text: qsTr("移除关联…"); enabled: !dialog.stale && binding.currentIndex > 0 && !dialog.projects.audioIoBusy; onClicked: removeConfirmation.open() }
        Button { text: qsTr("关闭"); onClicked: dialog.close() }
    }
    Dialog {
        id: removeConfirmation; objectName: "removeSequenceSubtitleConfirmation"
        parent: Overlay.overlay; anchors.centerIn: parent; modal: true; title: qsTr("移除字幕关联")
        width: Math.min(440, parent.width - 32); height: Math.min(220, parent.height - 32); palette: dialog.palette
        background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
        contentItem: Label { text: qsTr("只移除当前剪辑中的这条字幕关联，独立字幕、录音和其他剪辑版本仍保留。"); wrapMode: Text.Wrap }
        footer: DialogButtonBox {
            Button { text: qsTr("取消"); onClicked: removeConfirmation.close() }
            Button { objectName: "confirmRemoveSequenceSubtitle"; text: qsTr("移除"); enabled: !dialog.stale && !dialog.projects.audioIoBusy; onClicked: {
                var item = dialog.selectedBinding()
                if (item && dialog.projects.removeEditSequenceSubtitleBinding(dialog.baseline, item.id, true)) { dialog.saved(); dialog.close() }
                else { dialog.localError = dialog.projects.errorMessage; removeConfirmation.close() }
            } }
        }
    }
}
