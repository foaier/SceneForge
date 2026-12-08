import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceVideoTransitionsDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property var pendingRequest: ({})
    property string entryId: ""
    property string localError: ""
    property bool stale: false
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    readonly property var selected: (report.transitions || [])[selection.currentIndex] || ({})
    readonly property var choices: clipChoices()
    readonly property var styles: [
        {key: "dissolve", label: qsTr("叠化／单片段淡入淡出")}, {key: "black", label: qsTr("经过黑场")},
        {key: "wipeRight", label: qsTr("向右遮挡")}, {key: "wipeLeft", label: qsTr("向左遮挡")},
        {key: "wipeDown", label: qsTr("向下遮挡")}, {key: "wipeUp", label: qsTr("向上遮挡")}
    ]
    signal saved()
    signal previewRequested(var snapshot)
    title: qsTr("画面转场与淡入淡出"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(940, parent.width - 32); height: Math.min(900, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"; palette.base: "#1E2023"
    palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function clipChoices() {
        var result = [{id: "", label: qsTr("无片段（用于单边淡入／淡出）")}].concat(report.clips || [])
        for (var item of (report.transitions || [])) {
            for (var id of [item.settings.leftClipId, item.settings.rightClipId]) {
                if (id && !result.some(function(c) { return c.id === id })) result.push({id: id, label: qsTr("已缺失的片段 · ") + id.substring(0, 8)})
            }
        }
        return result
    }
    function invalidate() { impact = ({}); pendingRequest = ({}); if (confirm) confirm.checked = false; localError = "" }
    function loadValues(values) {
        entryId = values.id || ""; name.text = values.name || ""; activeTransition.checked = Boolean(values.enabled)
        style.currentIndex = Math.max(0, styles.findIndex(function(s) { return s.key === values.kind }))
        left.currentIndex = Math.max(0, choices.findIndex(function(c) { return c.id === values.leftClipId }))
        right.currentIndex = Math.max(0, choices.findIndex(function(c) { return c.id === values.rightClipId }))
        before.text = String(values.beforeFrames || 0); after.text = String(values.afterFrames || 0); invalidate()
    }
    function beginNew() {
        var result = projects.newEditSequenceVideoTransition(baseline)
        if (!result.ready) { localError = result.error || ""; return }
        selection.currentIndex = -1; loadValues(result.values)
    }
    function chooseEntry() { if (selected.id) loadValues(selected.settings); else beginNew() }
    function showEditor(value, preferredId) {
        baseline = value; report = projects.editSequenceVideoTransitions(value); stale = !report.ready
        selection.currentIndex = (report.transitions || []).findIndex(function(item) { return item.id === preferredId })
        if (selection.currentIndex < 0 && (report.transitions || []).length) selection.currentIndex = 0
        if (report.ready) chooseEntry(); else { entryId = ""; invalidate() }
        localError = report.error || ""; open()
    }
    function refresh(preferredId) { showEditor(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || ""), preferredId || entryId) }
    function integer(text) { return /^\d+$/.test(text.trim()) ? Number(text.trim()) : NaN }
    function request(remove) {
        if (remove) return {operation: "remove", id: selected.id || ""}
        return {operation: "upsert", id: entryId, name: name.text, kind: (styles[style.currentIndex] || {}).key || "",
            enabled: activeTransition.checked, leftClipId: (choices[left.currentIndex] || {}).id || "", rightClipId: (choices[right.currentIndex] || {}).id || "",
            beforeFrames: integer(before.text), afterFrames: integer(after.text)}
    }
    function preview(remove) {
        confirm.checked = false; pendingRequest = request(remove)
        impact = projects.previewEditSequenceVideoTransitions(baseline, pendingRequest); localError = impact.error || ""
    }
    function applyEdit() {
        if (!editable || !impact.canApply || !confirm.checked) { localError = qsTr("请先预览影响并确认。"); return }
        var preferredId = pendingRequest.id
        if (!projects.applyEditSequenceVideoTransitions(baseline, pendingRequest, impact.confirmation || "")) { localError = projects.errorMessage; return }
        refresh(preferredId); localError = qsTr("已保存，可播放核对，也可从剪辑历史撤销。"); saved()
    }
    Connections { target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; dialog.invalidate() } }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() { if (dialog.visible && (dialog.baseline.root !== dialog.projects.currentProjectPath || dialog.baseline.projectId !== dialog.projects.currentProjectId)) dialog.close() }
    }
    Connections { target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ScrollView {
        id: scroll; contentWidth: availableWidth; clip: true
        ColumnLayout { width: scroll.availableWidth; spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("选择同轨相邻两段设置转场；前段留空为淡入，后段留空为淡出。转场可以独立关闭。先预览影响，确认后保存，再播放实际结果。") }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                visible: Boolean(dialog.report.playbackError); text: dialog.report.playbackError || "" }
            ComboBox { id: selection; objectName: "sequenceTransitionSelection"; Layout.fillWidth: true; enabled: dialog.editable
                textRole: "label"; model: dialog.report.transitions || []; Accessible.name: qsTr("已保存的画面转场"); onActivated: dialog.chooseEntry() }
            Button { objectName: "newSequenceTransition"; text: qsTr("新建转场／淡入淡出"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.beginNew() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.selected.status || ""; visible: Boolean(dialog.selected.id) }
            Label { text: qsTr("转场名称") }
            TextField { id: name; objectName: "sequenceTransitionName"; Layout.fillWidth: true; enabled: dialog.editable; Accessible.name: qsTr("转场名称"); onTextChanged: dialog.invalidate() }
            CheckBox { id: activeTransition; objectName: "sequenceTransitionEnabled"; text: qsTr("启用此转场"); Accessible.name: text; enabled: dialog.editable; onCheckedChanged: dialog.invalidate() }
            ComboBox { id: style; objectName: "sequenceTransitionStyle"; Layout.fillWidth: true; enabled: dialog.editable
                model: dialog.styles; textRole: "label"; Accessible.name: qsTr("转场类型"); onCurrentIndexChanged: dialog.invalidate() }
            Label { text: qsTr("前一片段（留空为淡入）") }
            ComboBox { id: left; objectName: "sequenceTransitionLeft"; Layout.fillWidth: true; model: dialog.choices; textRole: "label"
                enabled: dialog.editable; Accessible.name: qsTr("转场前一片段"); onCurrentIndexChanged: dialog.invalidate() }
            Label { text: qsTr("后一片段（留空为淡出）") }
            ComboBox { id: right; objectName: "sequenceTransitionRight"; Layout.fillWidth: true; model: dialog.choices; textRole: "label"
                enabled: dialog.editable; Accessible.name: qsTr("转场后一片段"); onCurrentIndexChanged: dialog.invalidate() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("切点前／后时长，单位为当前版本帧；合计至少两帧。淡入的前时长填 0，淡出的后时长填 0；片段间叠化和遮挡需要足够的原素材余量。") }
            Label { text: qsTr("切点前持续帧数") }
            TextField { id: before; objectName: "sequenceTransitionBefore"; Layout.fillWidth: true; enabled: dialog.editable; Accessible.name: qsTr("切点前持续帧数"); onTextChanged: dialog.invalidate() }
            Label { text: qsTr("切点后持续帧数") }
            TextField { id: after; objectName: "sequenceTransitionAfter"; Layout.fillWidth: true; enabled: dialog.editable; Accessible.name: qsTr("切点后持续帧数"); onTextChanged: dialog.invalidate() }
            Button { objectName: "previewSequenceTransition"; text: qsTr("预览转场变化和影响"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.entryId) && ((dialog.report.clips || []).length > 0 || Boolean(dialog.selected.id)); onClicked: dialog.preview(false) }
            Button { objectName: "removeSequenceTransition"; text: qsTr("预览移除此转场"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.selected.id); onClicked: dialog.preview(true) }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: Boolean(dialog.impact.ready); text: (dialog.impact.notices || []).join("\n") }
            ListView { id: differences; objectName: "sequenceTransitionDifferences"; Layout.fillWidth: true; Layout.preferredHeight: 210; visible: Boolean(dialog.impact.ready)
                model: dialog.impact.changes || []; clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("画面转场逐项差异"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { id: row; required property var modelData; required property int index; width: differences.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；操作后：") + modelData.after
                    background: Rectangle { color: row.highlighted ? "#4B4233" : "#27292D"; border.color: row.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: row.Accessible.name; color: "#ECEDEF"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                    onClicked: differences.currentIndex = index
                }
            }
            CheckBox { id: confirm; objectName: "confirmSequenceTransition"; Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                text: qsTr("已核对转场两端、时长、来源余量和影响"); Accessible.name: text
                contentItem: Label { text: parent.text; wrapMode: Text.Wrap; textFormat: Text.PlainText; leftPadding: 40 } }
            Button { objectName: "applySequenceTransition"; text: qsTr("确认保存转场变化"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.applyEdit() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取后预览。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "previewSavedSequenceTransitions"; text: qsTr("预览已保存画面"); Accessible.name: text; enabled: dialog.editable
            onClicked: dialog.previewRequested(dialog.baseline) }
        Button { text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
