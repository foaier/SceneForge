import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceMulticamDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property var selectedIds: []
    property string selectedGroupId: ""
    property string syncId: ""
    property string audioId: ""
    property string cameraId: ""
    property bool stale: false
    property string localError: ""
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    readonly property string action: (operation.model[operation.currentIndex] || {}).key || "create"
    readonly property var group: (report.groups || []).find(function(item) { return item.id === selectedGroupId }) || ({})
    readonly property var sync: (report.syncGroups || []).find(function(item) { return item.id === syncId }) || ({})
    readonly property var cameras: (report.cameras || []).filter(function(item) { return (dialog.sync.memberIds || []).indexOf(item.id) >= 0 })
    readonly property var sounds: (report.sounds || []).filter(function(item) { return (dialog.sync.memberIds || []).indexOf(item.id) >= 0 })
    readonly property var selectable: (group.cameraIds || []).map(function(id, index) {
        var camera = (dialog.report.cameras || []).find(function(item) { return item.id === id })
        return {id:id,label:qsTr("机位 %1 · ").arg(index+1) + (camera ? camera.label : qsTr("来源已缺失"))}
    })
    onActionChanged: if (report.ready) chooseAction()
    signal saved()
    signal playbackRequested(var baseline, string groupId, string firstFrame, string endFrame)
    title: qsTr("多机位选段"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(940, parent.width - 32); height: Math.min(900, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirm) confirm.checked = false; localError = "" }
    function chooseSync() { selectedIds = []; audioId = (sounds[0] || {}).id || ""; invalidate() }
    function chooseAction() {
        groupName.text = action === "create" ? qsTr("多机位") : group.name || ""
        first.text = group.firstFrame || "0"; end.text = group.endFrame || "0"
        cameraId = (selectable[0] || {}).id || ""; invalidate()
    }
    function showMulticam(value) {
        baseline = value; report = projects.editSequenceMulticam(value); stale = !report.ready
        selectedGroupId = ((report.groups || [])[0] || {}).id || ""; syncId = ((report.syncGroups || [])[0] || {}).id || ""
        operation.currentIndex = (report.groups || []).length ? 1 : 0; chooseSync(); chooseAction()
        localError = report.error || ""; open()
    }
    function refresh() { showMulticam(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")) }
    function chooseSelection(groupId, camera, firstFrame, endFrame) {
        if (stale || !report.ready) return
        selectedGroupId = groupId; operation.currentIndex = 1; chooseAction()
        cameraId = camera; first.text = firstFrame; end.text = endFrame; invalidate()
    }
    function choose(id, checked) {
        selectedIds = checked ? (selectedIds.indexOf(id) < 0 ? selectedIds.concat([id]) : selectedIds) : selectedIds.filter(function(value) { return value !== id })
        invalidate()
    }
    function values() {
        return {operation:action,groupId:action === "create" ? "" : selectedGroupId,name:action === "create" || action === "rename" ? groupName.text : "",
            syncGroupId:action === "create" ? syncId : "",audioId:action === "create" ? audioId : "",cameraIds:action === "create" ? selectedIds : [],
            cameraId:action === "select" ? cameraId : "",firstFrame:action === "select" ? first.text : "0",endFrame:action === "select" ? end.text : "0"}
    }
    function preview() { confirm.checked = false; impact = projects.previewEditSequenceMulticam(baseline, values()); localError = impact.error || "" }
    function apply() {
        if (!editable || !impact.canApply || !confirm.checked) { localError = qsTr("请先预览影响并确认。"); return }
        if (!projects.applyEditSequenceMulticam(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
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
                text: qsTr("先在“同步关系”中播放核对并确认机位和声音的相对时间。这里保留原机位与声音，另建输出轨逐段选取画面。多机位编号按勾选顺序排列。") }
            ComboBox { id: operation; objectName: "multicamOperation"; Layout.fillWidth: true; textRole: "label"; enabled: dialog.editable; Accessible.name: qsTr("多机位操作")
                model: [{key:"create",label:qsTr("建立多机位")},{key:"select",label:qsTr("选择区间的机位")},{key:"rename",label:qsTr("重命名关系")},{key:"remove",label:qsTr("移除关系，保留片段")}] }
            ComboBox { objectName: "multicamGroup"; Layout.fillWidth: true; textRole: "name"; model: dialog.report.groups || []
                currentIndex: model.findIndex(function(item) { return item.id === dialog.selectedGroupId }); visible: dialog.action !== "create"; enabled: dialog.editable; Accessible.name: qsTr("多机位组")
                onActivated: { dialog.selectedGroupId = (model[currentIndex] || {}).id || ""; dialog.chooseAction() } }
            TextField { id: groupName; objectName: "multicamName"; Layout.fillWidth: true; visible: dialog.action === "create" || dialog.action === "rename"; enabled: dialog.editable
                Accessible.name: qsTr("多机位名称"); placeholderText: qsTr("多机位名称"); maximumLength: 200; onTextChanged: dialog.invalidate() }
            ComboBox { objectName: "multicamSync"; Layout.fillWidth: true; textRole: "name"; model: dialog.report.syncGroups || []; visible: dialog.action === "create"
                currentIndex: model.findIndex(function(item) { return item.id === dialog.syncId }); enabled: dialog.editable; Accessible.name: qsTr("已确认的同步组")
                onActivated: { dialog.syncId = (model[currentIndex] || {}).id || ""; dialog.chooseSync() } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: dialog.action === "create" && !dialog.cameras.length
                text: qsTr("没有可选机位。请先添加视频和声音片段，并在“同步关系”中将它们确认为同一组。") }
            ListView { id: members; objectName: "multicamCameras"; Layout.fillWidth: true; Layout.preferredHeight: 180; visible: dialog.action === "create"
                model: dialog.cameras; clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("选择 2 至 16 路机位，空格切换"); ScrollBar.vertical: ScrollBar {}
                onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { if (members.activeFocus) FocusNavigation.reveal(members) })
                Keys.onSpacePressed: { var item = model[currentIndex]; if (item && dialog.editable) dialog.choose(item.id, dialog.selectedIds.indexOf(item.id) < 0) }
                delegate: CheckDelegate { id: member; required property var modelData; required property int index; width: members.width; highlighted: ListView.isCurrentItem
                    enabled: dialog.editable; checked: dialog.selectedIds.indexOf(modelData.id) >= 0
                    text: (checked ? qsTr("机位 %1 · ").arg(dialog.selectedIds.indexOf(modelData.id)+1) : "") + modelData.label; Accessible.name: text
                    onClicked: { members.currentIndex = index; dialog.choose(modelData.id, checked) }
                    background: Rectangle { color: member.highlighted ? "#4B4233" : "#27292D"; border.color: member.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: member.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; rightPadding: 40; color: "#ECEDEF" } }
            }
            ComboBox { objectName: "multicamAudio"; Layout.fillWidth: true; textRole: "label"; model: dialog.sounds; visible: dialog.action === "create"
                currentIndex: model.findIndex(function(item) { return item.id === dialog.audioId }); enabled: dialog.editable; Accessible.name: qsTr("同步声音片段")
                onActivated: { dialog.audioId = (model[currentIndex] || {}).id || ""; dialog.invalidate() } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: dialog.action !== "create"
                text: dialog.group.message || qsTr("暂无多机位组，请先建立。") }
            Button { objectName: "previewMulticamSources"; text: qsTr("同时预览机位与参考声音…"); Accessible.name: text
                visible: dialog.action !== "create"; enabled: dialog.editable && Boolean(dialog.group.ready)
                onClicked: dialog.playbackRequested(dialog.baseline, dialog.selectedGroupId, dialog.group.firstFrame, dialog.group.endFrame) }
            ComboBox { objectName: "multicamCamera"; Layout.fillWidth: true; textRole: "label"; model: dialog.selectable; visible: dialog.action === "select"
                currentIndex: model.findIndex(function(item) { return item.id === dialog.cameraId }); enabled: dialog.editable; Accessible.name: qsTr("选段使用的机位")
                onActivated: { dialog.cameraId = (model[currentIndex] || {}).id || ""; dialog.invalidate() } }
            Label { text: qsTr("选段入点／出点（序列帧，出点不含）"); visible: dialog.action === "select" }
            TextField { id: first; objectName: "multicamFirst"; Layout.fillWidth: true; visible: dialog.action === "select"; enabled: dialog.editable; Accessible.name: qsTr("选段入点帧"); onTextChanged: dialog.invalidate() }
            TextField { id: end; objectName: "multicamEnd"; Layout.fillWidth: true; visible: dialog.action === "select"; enabled: dialog.editable; Accessible.name: qsTr("选段出点帧"); onTextChanged: dialog.invalidate() }
            ListView { id: syncStates; objectName: "multicamStates"; Layout.fillWidth: true; Layout.preferredHeight: 180; visible: dialog.action !== "create"
                model: (dialog.group.sources || []).concat(dialog.group.output || []); clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("机位、声音及输出同步状态"); ScrollBar.vertical: ScrollBar {}
                // 列表取得焦点时先露出完整区域，避免只滚动到第一条导致余下状态被遮住。
                onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { if (syncStates.activeFocus) FocusNavigation.reveal(syncStates) })
                delegate: ItemDelegate { id: stateRow; required property var modelData; required property int index; width: syncStates.width; highlighted: ListView.isCurrentItem
                    text: modelData.label + "\n" + modelData.message; Accessible.name: text; onClicked: syncStates.currentIndex = index
                    background: Rectangle { color: stateRow.highlighted ? "#4B4233" : "#27292D"; border.color: stateRow.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: stateRow.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: stateRow.modelData.status === "aligned" ? "#ECEDEF" : "#E6BD74" } }
            }
            Button { objectName: "previewMulticam"; text: qsTr("预览选段影响"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: (dialog.impact.notices || []).join("\n") }
            ListView { id: changes; objectName: "multicamChanges"; Layout.fillWidth: true; Layout.preferredHeight: 180; visible: Boolean(dialog.impact.ready)
                model: dialog.impact.changes || []; clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("多机位操作逐项差异"); ScrollBar.vertical: ScrollBar {}
                onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { if (changes.activeFocus) FocusNavigation.reveal(changes) })
                delegate: ItemDelegate { id: change; required property var modelData; required property int index; width: changes.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；操作后：") + modelData.after
                    background: Rectangle { color: change.highlighted ? "#4B4233" : "#27292D"; border.color: change.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: change.Accessible.name; color: "#ECEDEF"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                    onClicked: changes.currentIndex = index }
            }
            CheckBox { id: confirm; objectName: "confirmMulticam"; Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                text: qsTr("已核对机位、选段范围、同步声音及本次变更"); Accessible.name: text
                contentItem: Label { text: parent.text; wrapMode: Text.Wrap; textFormat: Text.PlainText; leftPadding: 40 } }
            Button { objectName: "applyMulticam"; text: qsTr("确认应用"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.apply() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取并预览。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
