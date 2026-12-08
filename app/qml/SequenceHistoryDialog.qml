import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceHistoryDialog"
    required property var projects
    property var baseline: ({})
    property var history: ({})
    property var comparison: ({})
    property bool stale: false
    property string localError: ""
    signal restored()
    title: qsTr("剪辑历史与版本比较")
    parent: Overlay.overlay; anchors.centerIn: parent; modal: true; focus: true
    width: Math.min(900, parent.width - 32); height: Math.min(760, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { comparison = {}; consent.checked = false; localError = "" }
    function populate() {
        invalidate()
        var sequence = baseline.sequence || {}
        if (mode.currentIndex === 0) {
            targets.model = (history.entries || []).map(function(e) {
                return {id:e.id, name:(e.current ? qsTr("[当前] ") : "") + e.createdAt + " · " + e.summary}
            })
        } else {
            targets.model = projects.editSequences.filter(function(s) {
                return s.sequenceId === sequence.sequenceId && s.versionId !== sequence.versionId
            }).map(function(s) { return {id:s.versionId, name:s.name} })
        }
        targets.currentIndex = targets.count ? 0 : -1
    }
    function showHistory(value) {
        baseline = value; stale = false; mode.currentIndex = 0
        history = projects.editSequenceHistory(baseline); populate()
        if (!history.ready) localError = history.error || qsTr("无法读取剪辑历史。")
        open()
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; consent.checked = false } }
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
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: qsTr("当前版本：%1。差异按“当前 → 所选”显示；查看不改变内容。恢复前的内容和旧分支仍保留在历史中。")
                .arg(dialog.baseline.sequence ? dialog.baseline.sequence.name : "") }
        ComboBox { id: mode; objectName: "sequenceHistoryMode"; Layout.fillWidth: true; model: [qsTr("本版本编辑历史"), qsTr("同一序列的其他版本")]
            Accessible.name: qsTr("剪辑比较范围"); enabled: !dialog.stale; onActivated: dialog.populate() }
        ComboBox { id: targets; objectName: "sequenceHistoryTarget"; Layout.fillWidth: true; textRole: "name"
            Accessible.name: qsTr("剪辑比较目标"); enabled: !dialog.stale; onActivated: dialog.invalidate() }
        Button { objectName: "compareSequenceHistory"; text: qsTr("查看差异"); enabled: !dialog.stale && targets.currentIndex >= 0
            onClicked: {
                dialog.invalidate()
                var id = targets.model[targets.currentIndex].id
                dialog.comparison = mode.currentIndex === 0 ? dialog.projects.compareEditSequenceHistory(dialog.baseline, id)
                    : dialog.projects.compareEditSequenceVersion(dialog.baseline, id)
                if (!dialog.comparison.ready) dialog.localError = dialog.comparison.error
            } }
        Label { Layout.fillWidth: true; visible: dialog.stale || dialog.localError.length > 0; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#FFB4A9"
            text: dialog.stale ? qsTr("作品已变化，请关闭后重新打开比较。已有预览不再用于恢复。") : dialog.localError }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; objectName: "sequenceDifferenceCount"
            text: dialog.comparison.ready ? qsTr("差异 %1 项 · 所选：%2").arg((dialog.comparison.changes || []).length).arg(dialog.comparison.targetName)
                : targets.count ? qsTr("选择历史或其他版本后查看差异。") : qsTr("没有可比较的其他版本，可先复制当前版本。") }
        ListView {
            id: differences; objectName: "sequenceDifferences"; Layout.fillWidth: true; Layout.fillHeight: true
            clip: true; spacing: 6; model: dialog.comparison.changes || []; activeFocusOnTab: true
            Accessible.name: qsTr("剪辑差异列表"); ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                required property var modelData
                width: differences.width; height: detail.implicitHeight + 20
                Accessible.name: modelData.field + qsTr("；当前：") + modelData.before + qsTr("；所选：") + modelData.after
                contentItem: Label { id: detail; textFormat: Text.PlainText; wrapMode: Text.Wrap
                    text: modelData.field + "\n" + qsTr("当前：%1\n所选：%2").arg(modelData.before).arg(modelData.after) }
                onClicked: forceActiveFocus()
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
            text: qsTr("每版最多 1000 条历史、64 MiB，作品历史合计最多 256 MiB。达到上限会保留原内容，不自动清理。单版达到上限可复制为独立版本继续；复制不会减少作品历史总量。") }
        CheckBox { id: consent; objectName: "confirmSequenceHistoryRestore"; Layout.fillWidth: true
            text: qsTr("确认将所选历史恢复为当前版本的新状态"); Accessible.name: text
            visible: mode.currentIndex === 0
            enabled: !dialog.stale && Boolean(dialog.comparison.ready) && (dialog.comparison.changes || []).length > 0 }
    }
    footer: DialogButtonBox {
        Button { objectName: "restoreSequenceHistory"; text: qsTr("恢复所选历史")
            visible: mode.currentIndex === 0; enabled: consent.enabled && consent.checked && !dialog.projects.audioIoBusy
            onClicked: {
                if (dialog.projects.restoreEditSequenceHistory(dialog.baseline, dialog.comparison.entryId, true)) { dialog.restored(); dialog.close() }
                else dialog.localError = dialog.projects.errorMessage
            } }
        Button { objectName: "closeSequenceHistory"; text: qsTr("关闭"); onClicked: dialog.close() }
    }
}
