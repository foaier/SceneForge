import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceMoveDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var selectedIds: []
    property var impact: ({})
    property bool stale: false
    property string localError: ""
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    signal saved()
    title: qsTr("跨轨移动"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(900, parent.width - 32); height: Math.min(860, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirm) confirm.checked = false; localError = "" }
    function showMove(value) {
        baseline = value; report = projects.editSequenceMoveItems(value); selectedIds = []; offset.text = "1"
        invalidate(); stale = !report.ready; localError = report.error || ""; open()
    }
    function refresh() { showMove(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")) }
    function choose(id, checked) {
        selectedIds = checked ? selectedIds.concat([id]) : selectedIds.filter(function(value) { return value !== id })
        invalidate()
    }
    function preview() {
        confirm.checked = false
        impact = projects.previewEditSequenceMove(baseline, selectedIds, offset.text)
        localError = impact.error || ""
    }
    function applyMove() {
        if (!editable || !impact.canApply || !confirm.checked) { localError = qsTr("请先预览并确认本次影响。"); return }
        if (!projects.applyEditSequenceMove(baseline, selectedIds, offset.text, impact.confirmation || "")) {
            localError = projects.errorMessage; return
        }
        var message = qsTr("已移动 %1 项，因锁定或同步组保护跳过 %2 项。可从剪辑历史整体撤销。").arg(impact.moved).arg(impact.skipped)
        refresh(); localError = message; saved()
    }
    Connections { target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; dialog.invalidate() } }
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
            width: scroll.availableWidth; spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("选中需要一起移动的画面、声音、图形或字幕。正数向后移动，负数向前移动；位移使用当前版本帧率。开启联动的同步组会展开；存在锁定或缺失成员时整组保持原位，预览会逐项说明。") }
            Flow { Layout.fillWidth: true; spacing: 8
                Button { objectName: "selectAllSequenceMove"; text: qsTr("全选"); Accessible.name: text; enabled: dialog.editable
                    onClicked: { dialog.selectedIds = (dialog.report.items || []).map(function(item) { return item.id }); dialog.invalidate() } }
                Button { objectName: "clearSequenceMove"; text: qsTr("清空选择"); Accessible.name: text; enabled: dialog.editable
                    onClicked: { dialog.selectedIds = []; dialog.invalidate() } }
                Label { text: qsTr("已选择 %1 项").arg(dialog.selectedIds.length) }
            }
            ListView {
                id: members; objectName: "sequenceMoveMembers"; Layout.fillWidth: true; Layout.preferredHeight: 210
                clip: true; model: dialog.report.items || []; boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("移动内容选择")
                ScrollBar.vertical: ScrollBar {}
                Keys.onSpacePressed: {
                    var item = model[currentIndex]
                    if (dialog.editable && item) dialog.choose(item.id, dialog.selectedIds.indexOf(item.id) < 0)
                }
                delegate: CheckDelegate {
                    id: memberRow
                    required property var modelData
                    required property int index
                    width: members.width; enabled: dialog.editable
                    checked: dialog.selectedIds.indexOf(modelData.id) >= 0
                    text: modelData.label + " · " + modelData.position + (modelData.locked ? qsTr(" · 已锁定，将跳过") : "")
                    Accessible.name: text
                    background: Rectangle { color: memberRow.hovered || memberRow.checked ? "#303338" : "#27292D"
                        border.color: memberRow.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: memberRow.text; color: "#ECEDEF"; textFormat: Text.PlainText; wrapMode: Text.Wrap
                        leftPadding: 4; rightPadding: 48; verticalAlignment: Text.AlignVCenter }
                    onClicked: { members.currentIndex = index; dialog.choose(modelData.id, checked) }
                }
            }
            Label { text: qsTr("位移帧数") }
            TextField { id: offset; objectName: "sequenceMoveOffset"; Layout.fillWidth: true; text: "1"; Accessible.name: qsTr("位移帧数，负数向前")
                enabled: dialog.editable; onTextChanged: dialog.invalidate() }
            Button { objectName: "previewSequenceMove"; text: qsTr("预览移动影响"); Accessible.name: text
                enabled: dialog.editable && dialog.selectedIds.length > 0; onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; visible: Boolean(dialog.impact.ready); wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: (dialog.impact.notices || []).join("\n") }
            ListView {
                id: changes; objectName: "sequenceMoveChanges"; Layout.fillWidth: true; Layout.preferredHeight: 180; visible: Boolean(dialog.impact.ready)
                model: dialog.impact.changes || []; clip: true; boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("逐项移动影响")
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: changeRow
                    required property var modelData
                    required property int index
                    width: changes.width; highlighted: ListView.isCurrentItem
                    text: modelData.label + "\n" + (modelData.skipped ? qsTr("跳过：锁定或同步组保护，保持 %1。").arg(modelData.before)
                        : modelData.before + " → " + modelData.after)
                    Accessible.name: text
                    background: Rectangle { color: changeRow.highlighted ? "#4B4233" : changeRow.hovered ? "#363A40" : "#27292D"
                        border.color: changeRow.highlighted || changeRow.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: changeRow.text; color: "#ECEDEF"; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                    onClicked: changes.currentIndex = index
                }
            }
            CheckBox { id: confirm; objectName: "confirmSequenceMove"; Layout.fillWidth: true
                text: qsTr("已检查移动范围、锁定跳过项及时间关系变化"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.impact.canApply)
                contentItem: Label { text: parent.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; leftPadding: 40; verticalAlignment: Text.AlignVCenter } }
            Button { objectName: "applySequenceMove"; text: qsTr("确认移动"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.applyMove() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取并选择范围。旧预览不能写入。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceMove"; text: qsTr("重新读取并清空选择"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
