import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceVideoRetimeDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property bool stale: false
    property string localError: ""
    readonly property var selected: (report.clips || [])[clip.currentIndex] || ({})
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    signal saved()
    signal previewRequested(var snapshot)
    title: qsTr("画面变速、倒放与定格"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(940, parent.width - 32); height: Math.min(900, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirm) confirm.checked = false; localError = "" }
    function chooseClip() {
        sourceIn.text = String(selected.sourceIn || 0); sourceOut.text = String(selected.sourceOut || 0)
        numerator.text = String(selected.numerator || 1); denominator.text = String(selected.denominator || 1)
        mode.currentIndex = selected.freezeFrame >= 0 ? 2 : selected.reverse ? 1 : 0
        freezeFrame.text = String(selected.freezeFrame >= 0 ? selected.freezeFrame : selected.sourceIn || 0)
        duration.text = String(selected.durationFrames || 1); invalidate()
    }
    function showEditor(value) {
        baseline = value; report = projects.editSequenceVideoRetime(value); stale = !report.ready
        clip.currentIndex = (report.clips || []).length ? 0 : -1; chooseClip(); localError = report.error || ""; open()
    }
    function refresh() { showEditor(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")) }
    function integer(text) { return /^-?\d+$/.test(text.trim()) ? Number(text.trim()) : NaN }
    function values() {
        return {clipId: selected.id || "", sourceIn: integer(sourceIn.text), sourceOut: integer(sourceOut.text),
            numerator: mode.currentIndex === 2 ? 1 : integer(numerator.text), denominator: mode.currentIndex === 2 ? 1 : integer(denominator.text),
            reverse: mode.currentIndex === 1, freezeFrame: mode.currentIndex === 2 ? integer(freezeFrame.text) : -1,
            freezeDuration: mode.currentIndex === 2 ? integer(duration.text) : 0}
    }
    function preview() { confirm.checked = false; impact = projects.previewEditSequenceVideoRetime(baseline, values()); localError = impact.error || "" }
    function applyEdit() {
        if (!editable || !impact.canApply || !confirm.checked) { localError = qsTr("请先预览影响并确认。"); return }
        var selectedId = selected.id
        if (!projects.applyEditSequenceVideoRetime(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
        refresh(); clip.currentIndex = Math.max(0, (report.clips || []).findIndex(function(item) { return item.id === selectedId })); chooseClip()
        localError = qsTr("已保存，请播放核对；可从剪辑历史撤销。"); saved()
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
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("选择原素材入出点和播放方式，预览差异后确认保存。变速只改变所选画面；声音、字幕和其他片段须另外核对，原件保持不变。") }
            ComboBox { id: clip; objectName: "sequenceRetimeClip"; Layout.fillWidth: true; textRole: "label"; model: dialog.report.clips || []
                enabled: dialog.editable; Accessible.name: qsTr("变速画面片段"); onActivated: dialog.chooseClip() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.selected.id ? qsTr("原素材 %1/%2 fps，共 %3 帧；当前片段从版本第 %4 帧起，持续 %5 帧。%6")
                    .arg(dialog.selected.sourceRateNumerator).arg(dialog.selected.sourceRateDenominator).arg(dialog.selected.sourceFrames)
                    .arg(dialog.selected.startFrame).arg(dialog.selected.durationFrames).arg(dialog.selected.locked ? qsTr("片段已锁定。") : "") : qsTr("请先加入画面片段。") }
            Label { text: qsTr("原素材入点（含）／出点（不含），单位为原素材帧") }
            TextField { id: sourceIn; objectName: "sequenceRetimeSourceIn"; Layout.fillWidth: true; enabled: dialog.editable; Accessible.name: qsTr("变速原素材入点"); onTextChanged: dialog.invalidate() }
            TextField { id: sourceOut; objectName: "sequenceRetimeSourceOut"; Layout.fillWidth: true; enabled: dialog.editable; Accessible.name: qsTr("变速原素材出点，不含"); onTextChanged: dialog.invalidate() }
            ComboBox { id: mode; objectName: "sequenceRetimeMode"; Layout.fillWidth: true; enabled: dialog.editable
                model: [qsTr("正向播放"), qsTr("倒放"), qsTr("定格")]; Accessible.name: qsTr("画面播放方式"); onCurrentIndexChanged: dialog.invalidate() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: mode.currentIndex !== 2
                text: qsTr("倍速 = 分子 ÷ 分母。例：2/1 为两倍速，1/2 为半速，1/1 为正常速度。使用约分后的分数，两数各为 1–1000，倍速范围 1/16–16。") }
            TextField { id: numerator; objectName: "sequenceRetimeNumerator"; Layout.fillWidth: true; visible: mode.currentIndex !== 2; enabled: dialog.editable
                Accessible.name: qsTr("倍速分子"); onTextChanged: dialog.invalidate() }
            TextField { id: denominator; objectName: "sequenceRetimeDenominator"; Layout.fillWidth: true; visible: mode.currentIndex !== 2; enabled: dialog.editable
                Accessible.name: qsTr("倍速分母"); onTextChanged: dialog.invalidate() }
            Label { visible: mode.currentIndex === 2; text: qsTr("定格原素材帧号／持续的版本帧数") }
            TextField { id: freezeFrame; objectName: "sequenceRetimeFreezeFrame"; Layout.fillWidth: true; visible: mode.currentIndex === 2; enabled: dialog.editable
                Accessible.name: qsTr("定格原素材帧号"); onTextChanged: dialog.invalidate() }
            TextField { id: duration; objectName: "sequenceRetimeFreezeDuration"; Layout.fillWidth: true; visible: mode.currentIndex === 2; enabled: dialog.editable
                Accessible.name: qsTr("定格持续的版本帧数"); onTextChanged: dialog.invalidate() }
            Button { objectName: "previewSequenceVideoRetime"; text: qsTr("预览时间变化和影响"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.selected.id); onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: Boolean(dialog.impact.ready); text: (dialog.impact.notices || []).join("\n") }
            ListView { id: differences; objectName: "sequenceRetimeDifferences"; Layout.fillWidth: true; Layout.preferredHeight: 210; visible: Boolean(dialog.impact.ready)
                model: dialog.impact.changes || []; clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("时间重映射逐项差异"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { id: row; required property var modelData; required property int index; width: differences.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；操作后：") + modelData.after
                    background: Rectangle { color: row.highlighted ? "#4B4233" : "#27292D"; border.color: row.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: row.Accessible.name; color: "#ECEDEF"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                    onClicked: differences.currentIndex = index
                }
            }
            CheckBox { id: confirm; objectName: "confirmSequenceVideoRetime"; Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                text: qsTr("已核对片段长度、相邻内容、声音与字幕影响"); Accessible.name: text
                contentItem: Label { text: parent.text; wrapMode: Text.Wrap; textFormat: Text.PlainText; leftPadding: 40 } }
            Button { objectName: "applySequenceVideoRetime"; text: qsTr("确认保存播放方式"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.applyEdit() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取后预览。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "previewSavedSequenceRetime"; text: qsTr("预览已保存画面"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.selected.id)
            onClicked: dialog.previewRequested(dialog.baseline) }
        Button { text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
