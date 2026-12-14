import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceSubtitleDialog"
    required property var projects
    property var baseline: ({})
    property var info: ({})
    property var organization: ({})
    readonly property string groupImpact: relatedGroups()
    property var trackChoices: []
    property string localError: ""
    property bool stale: false
    signal saved()
    signal inspectOrigin(string contentId)
    signal editStyle(var baseline, string bindingId)
    title: qsTr("字幕与剪辑关联")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(780, parent.width - 32); height: Math.min(740, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function selectedBinding() { return binding.currentIndex > 0 ? baseline.sequence.subtitleBindings[binding.currentIndex - 1] : null }
    function relatedGroups() {
        var item = selectedBinding()
        return (organization.groups || []).filter(function(g) { return item && g.memberIds.indexOf(item.id) >= 0 }).map(function(g) {
            return g.name + " · " + (g.uses || []).map(function(u) { return (u.episodeTitle || "") + " · " + (u.language || "") + " · " + u.versionName + " / " + u.groupName }).join("；")
        }).join("\n")
    }
    function selectBinding() {
        var item = selectedBinding()
        visibleBinding.checked = !item || item.visible !== false
        trackChoices = (info.choices || []).filter(function(t) { return !t.externalSource || (item && item.trackId === t.id) })
        track.model = trackChoices.map(function(t, i) { return qsTr("%1 · %2 · 字幕轨 %3 · %4 · %5 段")
            .arg(t.episodeTitle || "").arg(t.language).arg(i + 1).arg(t.coordinateLabel).arg(t.segments.length) })
        track.currentIndex = item ? trackChoices.findIndex(function(t) { return t.id === item.trackId }) : 0
        sourceIn.text = item ? String(item.sourceInMilliseconds) : "0"
        sourceOut.text = item ? String(item.sourceOutMilliseconds) : String(trackEnd())
        start.text = item ? String(item.startSample) : "0"
    }
    function trackEnd() {
        var chosen = trackChoices[track.currentIndex]; var end = 0
        if (chosen) for (var segment of chosen.segments) end = Math.max(end, segment.endMilliseconds)
        return end
    }
    function showBindings(value) {
        baseline = value; info = projects.editSequenceSubtitleInfo(value); localError = ""; stale = false
        organization = projects.editSequenceGroups(value)
        refreshBindingModel()
        binding.currentIndex = 0; selectBinding(); open()
    }
    function refreshBindingModel() {
        binding.model = [qsTr("新增关联")].concat((baseline.sequence.subtitleBindings || []).map(function(b, i) {
            return qsTr("%1 · 关联 %2 · 序列第 %3 秒").arg(b.visible === false ? qsTr("隐藏") : qsTr("显示"))
                .arg(i + 1).arg((b.startSample / 48000).toFixed(3))
        }))
    }
    function changePresentation(visible, direction) {
        var item = selectedBinding()
        if (!item) return
        if (!projects.changeEditSequenceSubtitlePresentation(baseline, item.id, visible, direction)) {
            localError = projects.errorMessage; visibleBinding.checked = item.visible !== false; return
        }
        baseline = projects.editSequenceSnapshot(baseline.sequence.versionId)
        info = projects.editSequenceSubtitleInfo(baseline); stale = false; localError = ""
        organization = projects.editSequenceGroups(baseline)
        refreshBindingModel()
        binding.currentIndex = baseline.sequence.subtitleBindings.findIndex(function(b) { return b.id === item.id }) + 1
        visibleBinding.checked = visible
        // 组织操作不提交或丢弃尚未确认的源范围与位置草稿。
        saved()
    }
    function save() {
        if (![sourceIn.text, sourceOut.text, start.text].every(function(t) { return t.trim().length > 0 })) { localError = qsTr("请填写全部时间范围。"); return }
        var chosen = trackChoices[track.currentIndex]; var item = selectedBinding()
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
            Label { objectName: "subtitleGroupImpact"; Layout.fillWidth: true; visible: dialog.groupImpact.length > 0; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("此关联所属单元及关联版本：\n%1\n修改只作用于当前版本的字幕关联，其他复用实例及字幕原文保持不变。").arg(dialog.groupImpact) }
            Button { objectName: "inspectSequenceSubtitleOrigin"; text: qsTr("查看所选关联的来源…"); enabled: !dialog.stale && binding.currentIndex > 0
                onClicked: dialog.inspectOrigin(dialog.selectedBinding().id) }
            Flow {
                Layout.fillWidth: true; spacing: 8
                CheckBox { id: visibleBinding; objectName: "sequenceSubtitleVisible"; text: qsTr("显示所选关联")
                    Accessible.name: text; enabled: !dialog.stale && binding.currentIndex > 0 && !dialog.projects.audioIoBusy
                    onClicked: dialog.changePresentation(checked, 0) }
                Button { objectName: "moveSequenceSubtitleUp"; text: qsTr("上移"); Accessible.name: qsTr("字幕关联上移")
                    enabled: !dialog.stale && binding.currentIndex > 1 && !dialog.projects.audioIoBusy
                    onClicked: dialog.changePresentation(dialog.selectedBinding().visible !== false, -1) }
                Button { objectName: "moveSequenceSubtitleDown"; text: qsTr("下移"); Accessible.name: qsTr("字幕关联下移")
                    enabled: !dialog.stale && binding.currentIndex > 0 && binding.currentIndex < binding.count - 1 && !dialog.projects.audioIoBusy
                    onClicked: dialog.changePresentation(dialog.selectedBinding().visible !== false, 1) }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("同一时刻的字幕按关联顺序从上到下显示。隐藏与排序立即保存，可在剪辑历史中撤销；不会确认下方尚未保存的时间范围。隐藏的字幕不参与当前显示，重新显示时仍需通过原有映射检查。") }
            Label { text: qsTr("字幕来源（本集同语言或所选关联的原复用来源）") }
            ComboBox { id: track; objectName: "sequenceSubtitleTrack"; Layout.fillWidth: true; Accessible.name: qsTr("字幕来源轨")
                enabled: !dialog.stale; onActivated: { sourceIn.text = "0"; sourceOut.text = String(dialog.trackEnd()) } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                visible: Boolean(dialog.trackChoices[track.currentIndex] && dialog.trackChoices[track.currentIndex].externalSource)
                text: qsTr("此字幕来自其他分集或使用不同语言。下方的源时间以所选字幕来源的零点为准；确认只建立到当前版本的新映射，保留原文，不自动翻译。") }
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
        Button { objectName: "openSubtitleStyle"; text: qsTr("位置、样式与动画…"); Accessible.name: text; enabled: !dialog.stale && binding.currentIndex > 0 && !dialog.projects.audioIoBusy
            onClicked: { var item = dialog.selectedBinding(); var value = dialog.baseline; dialog.close(); dialog.editStyle(value, item.id) } }
        Button { objectName: "saveSequenceSubtitleBinding"; text: qsTr("确认当前修订与映射"); enabled: !dialog.stale && !dialog.projects.audioIoBusy; onClicked: dialog.save() }
        Button { objectName: "removeSequenceSubtitleBinding"; text: qsTr("移除关联…"); enabled: !dialog.stale && binding.currentIndex > 0 && !dialog.projects.audioIoBusy; onClicked: removeConfirmation.open() }
        Button { text: qsTr("关闭"); onClicked: dialog.close() }
    }
    Dialog {
        id: removeConfirmation; objectName: "removeSequenceSubtitleConfirmation"
        parent: Overlay.overlay; anchors.centerIn: parent; modal: true; closePolicy: Popup.CloseOnEscape; title: qsTr("移除字幕关联")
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
