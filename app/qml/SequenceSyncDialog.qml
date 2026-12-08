import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceSyncDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property var selectedIds: []
    property string referenceId: ""
    property string selectedGroupId: ""
    property bool stale: false
    property string localError: ""
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    readonly property var selectedGroup: (report.groups || []).find(function(item) { return item.id === selectedGroupId }) || ({})
    readonly property string action: (operation.model[operation.currentIndex] || {}).key || "create"
    onActionChanged: if (report.ready) chooseAction()
    readonly property bool defining: action === "create" || action === "rebase"
    readonly property var references: defining ? (report.items || []).filter(function(item) { return selectedIds.indexOf(item.id) >= 0 }) : (selectedGroup.members || [])
    onReferencesChanged: {
        if (!references.some(function(item) { return item.id === referenceId }))
            referenceId = references.length ? references[0].id : ""
    }
    onReferenceIdChanged: invalidate()
    signal saved()
    title: qsTr("同步关系"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(940, parent.width - 32); height: Math.min(900, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirm) confirm.checked = false; localError = "" }
    function selectGroup() {
        var available = (report.items || []).map(function(item) { return item.id })
        selectedIds = (selectedGroup.members || []).map(function(member) { return member.id }).filter(function(id) { return available.indexOf(id) >= 0 })
        groupName.text = selectedGroup.name || qsTr("同步组")
        referenceId = references.some(function(item) { return item.id === selectedGroup.referenceId })
            ? selectedGroup.referenceId : (references[0] || {}).id || ""
        invalidate()
    }
    function chooseAction() {
        if (action === "create") { selectedIds = []; groupName.text = qsTr("同步组"); referenceId = ""; invalidate() }
        else selectGroup()
    }
    function showSynchronization(value) {
        baseline = value; report = projects.editSequenceSynchronization(value); stale = !report.ready
        selectedGroupId = (report.groups || []).length ? report.groups[0].id : ""; operation.currentIndex = 0
        chooseAction(); localError = report.error || ""; open()
    }
    function refresh() { showSynchronization(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")) }
    function choose(id, checked) {
        selectedIds = checked ? (selectedIds.indexOf(id) < 0 ? selectedIds.concat([id]) : selectedIds) : selectedIds.filter(function(value) { return value !== id })
        invalidate()
    }
    function values() {
        return {operation:action, groupId:action === "create" ? "" : selectedGroup.id || "", name:defining ? groupName.text : "",
            memberIds:defining ? selectedIds : [], referenceId:defining || action === "resync" ? referenceId : ""}
    }
    function preview() { confirm.checked = false; impact = projects.previewEditSequenceSynchronization(baseline, values()); localError = impact.error || "" }
    function applySynchronization() {
        if (!editable || !impact.canApply || !confirm.checked) { localError = qsTr("请先预览影响并确认。"); return }
        if (!projects.applyEditSequenceSynchronization(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
        refresh(); localError = qsTr("已保存，可从剪辑历史整体撤销。"); saved()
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
        ColumnLayout {
            width: scroll.availableWidth; spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("先播放核对音画与字幕，再确认当前相对时间为基准。开启联动后，跨轨移动会展开整组；解除联动保留基准。这里核对时间关系，不自动识别对白或口型。静态图片与图形按起点对齐。") }
            ComboBox { id: operation; objectName: "sequenceSyncOperation"; Layout.fillWidth: true; textRole: "label"; enabled: dialog.editable; Accessible.name: qsTr("同步操作")
                model: [{key:"create",label:qsTr("创建同步组")},{key:"resync",label:qsTr("恢复原同步关系")},{key:"unlink",label:qsTr("解除移动联动")},
                    {key:"relink",label:qsTr("开启移动联动")},{key:"rebase",label:qsTr("重新确认基准与成员")},{key:"remove",label:qsTr("删除同步关系")}] }
            ComboBox { id: groups; objectName: "sequenceSyncGroup"; Layout.fillWidth: true; textRole: "name"; model: dialog.report.groups || []
                currentIndex: (dialog.report.groups || []).findIndex(function(item) { return item.id === dialog.selectedGroupId })
                enabled: dialog.editable && dialog.action !== "create"; Accessible.name: qsTr("已有同步组")
                onActivated: { dialog.selectedGroupId = (model[currentIndex] || {}).id || ""; dialog.selectGroup() } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: dialog.action !== "create"
                text: dialog.selectedGroup.id ? (dialog.selectedGroup.linked ? qsTr("跨轨移动时整组联动") : qsTr("已解除移动联动，原基准保留")) : qsTr("暂无同步组，请先创建。") }
            ListView { id: syncStates; objectName: "sequenceSyncStates"; Layout.fillWidth: true; Layout.preferredHeight: 145; visible: dialog.action !== "create"
                model: dialog.selectedGroup.members || []; clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("当前同步状态"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { id: stateRow; required property var modelData; required property int index; width: syncStates.width; highlighted: ListView.isCurrentItem
                    text: modelData.label + (modelData.reference ? qsTr("（参照）") : "") + "\n" + modelData.message; Accessible.name: text
                    background: Rectangle { color: stateRow.highlighted ? "#4B4233" : "#27292D"; border.color: stateRow.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: stateRow.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: stateRow.modelData.status === "aligned" ? "#ECEDEF" : "#E6BD74" }
                    onClicked: syncStates.currentIndex = index }
            }
            TextField { id: groupName; objectName: "sequenceSyncName"; Layout.fillWidth: true; visible: dialog.defining; enabled: dialog.editable
                Accessible.name: qsTr("同步组名称"); placeholderText: qsTr("同步组名称"); maximumLength: 200; onTextChanged: dialog.invalidate() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: dialog.action === "rebase"
                text: qsTr("重新确认会用下方勾选的现存内容替换旧成员范围，已删除成员不会加入新基准。至少选择两项，并在预览中核对变化。") }
            ListView { id: members; objectName: "sequenceSyncMembers"; Layout.fillWidth: true; Layout.preferredHeight: 170; visible: dialog.defining
                model: dialog.report.items || []; clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("选择同步成员，空格切换"); ScrollBar.vertical: ScrollBar {}
                Keys.onSpacePressed: { var item = model[currentIndex]; if (item && dialog.editable) dialog.choose(item.id, dialog.selectedIds.indexOf(item.id) < 0) }
                delegate: CheckDelegate { id: memberRow; required property var modelData; required property int index; width: members.width; highlighted: ListView.isCurrentItem
                    enabled: dialog.editable; checked: dialog.selectedIds.indexOf(modelData.id) >= 0
                    text: modelData.label + " · " + modelData.position + (modelData.locked ? qsTr("（已锁定）") : ""); Accessible.name: text
                    onClicked: { members.currentIndex = index; dialog.choose(modelData.id, checked) }
                    background: Rectangle { color: memberRow.highlighted ? "#4B4233" : "#27292D"; border.color: memberRow.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: memberRow.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; rightPadding: 40; color: "#ECEDEF" } }
            }
            ComboBox { id: reference; objectName: "sequenceSyncReference"; Layout.fillWidth: true; model: dialog.references; textRole: "label"
                currentIndex: dialog.references.findIndex(function(item) { return item.id === dialog.referenceId })
                visible: dialog.defining || dialog.action === "resync"; enabled: dialog.editable; Accessible.name: qsTr("同步参照片段")
                onActivated: dialog.referenceId = (dialog.references[currentIndex] || {}).id || "" }
            Button { objectName: "previewSequenceSync"; text: qsTr("预览同步影响"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: (dialog.impact.notices || []).join("\n") }
            ListView { id: differences; objectName: "sequenceSyncDifferences"; Layout.fillWidth: true; Layout.preferredHeight: 180; visible: Boolean(dialog.impact.ready)
                model: dialog.impact.changes || []; clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("同步操作逐项差异"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { id: row; required property var modelData; required property int index; width: differences.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；操作后：") + modelData.after
                    background: Rectangle { color: row.highlighted ? "#4B4233" : "#27292D"; border.color: row.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: row.Accessible.name; color: "#ECEDEF"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                    onClicked: differences.currentIndex = index }
            }
            CheckBox { id: confirm; objectName: "confirmSequenceSync"; Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                text: qsTr("已核对成员、参照、时间偏移及本次变更"); Accessible.name: text
                contentItem: Label { text: parent.text; wrapMode: Text.Wrap; textFormat: Text.PlainText; leftPadding: 40 } }
            Button { objectName: "applySequenceSync"; text: qsTr("确认应用"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.applySynchronization() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取并预览；旧结果不能写入。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceSync"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
