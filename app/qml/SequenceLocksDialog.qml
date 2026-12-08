import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceLocksDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property bool stale: false
    property string localError: ""
    readonly property var selected: (report.items || [])[items.currentIndex] || ({})
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    signal saved()
    title: qsTr("锁定保护"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(740, parent.width - 32); height: Math.min(700, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showLocks(value) {
        baseline = value; report = projects.editSequenceLocks(value); stale = !report.ready; localError = report.error || ""
        items.currentIndex = (report.items || []).length ? 0 : -1; open()
    }
    function refresh() {
        var id = selected.id
        baseline = projects.editSequenceSnapshot(baseline.sequence.versionId); report = projects.editSequenceLocks(baseline)
        stale = !report.ready; localError = report.error || ""
        items.currentIndex = (report.items || []).findIndex(function(item) { return item.id === id })
        if (items.currentIndex < 0 && (report.items || []).length) items.currentIndex = 0
    }
    function setLocked(value) {
        if (!projects.setEditSequenceLocked(baseline, selected.id || "", value)) { localError = projects.errorMessage; return }
        refresh(); saved()
    }
    Connections { target: dialog.projects
        function onDraftChanged() { if (dialog.visible) dialog.stale = true }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.root !== dialog.projects.currentProjectPath || dialog.baseline.projectId !== dialog.projects.currentProjectId)) dialog.close()
        }
    }
    Connections { target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ScrollView {
        id: scroll; contentWidth: availableWidth; clip: true
        ColumnLayout {
            width: scroll.availableWidth; spacing: 12
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("锁定仅作用于当前剪辑版本。轨道锁保护整条轨道及其中内容；片段或字幕关联也可单独锁定。锁定期间可预览、复制和添加注释。") }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("直接修改、删除、层级或版本规格变化涉及锁定内容时会整体拒绝。“跨轨移动”会先列出并跳过锁定内容，确认后只移动其余选中项。解锁单独保存，可撤销；恢复其他历史内容前，先检查当前锁定。") }
            Label { text: qsTr("选择轨道、片段或字幕关联") }
            ComboBox { id: items; objectName: "sequenceLockChoice"; Layout.fillWidth: true; model: dialog.report.items || []; textRole: "label"; Accessible.name: qsTr("锁定对象") }
            Label { objectName: "sequenceLockStatus"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: !dialog.selected.id ? qsTr("当前版本没有可锁定的内容。")
                    : (dialog.selected.locked ? qsTr("此对象自身已锁定。") : qsTr("此对象自身未锁定。"))
                      + (dialog.selected.inherited ? qsTr(" 所属轨道已锁定，即使解除自身锁定，内容仍受轨道保护。") : "") }
            Flow { Layout.fillWidth: true; spacing: 8
                Button { objectName: "lockSequenceObject"; text: qsTr("锁定所选对象"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.selected.id) && !dialog.selected.locked; onClicked: dialog.setLocked(true) }
                Button { objectName: "unlockSequenceObject"; text: qsTr("解除自身锁定"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.selected.locked); onClicked: dialog.setLocked(false) }
            }
            Label { Layout.fillWidth: true; text: qsTr("当前版本显式锁定：%1 项").arg(dialog.report.lockedCount || 0) }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#FFB4A9"; textFormat: Text.PlainText
                text: dialog.stale ? qsTr("作品已变化，请重新读取后操作。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceLocks"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
