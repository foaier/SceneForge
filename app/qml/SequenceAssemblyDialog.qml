import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceAssemblyDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property var rippleIds: []
    property bool stale: false
    property string localError: ""
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    readonly property string operation: (action.model[action.currentIndex] || {}).key || "copy"
    readonly property var selected: (report.items || [])[source.currentIndex] || ({})
    readonly property var targetTracks: (report.tracks || []).filter(function(item) { return item.kind === selected.kind })
    readonly property var selectedTrack: targetTracks[track.currentIndex] || ({})
    readonly property var targets: (report.items || []).filter(function(item) { return item.parentId === selectedTrack.id && item.id !== selected.id })
    readonly property var rippleChoices: (report.ripple || []).filter(function(item) { return item.id !== selectedTrack.id })
    readonly property string unit: selected.kind === "audio" ? qsTr("48 kHz 序列采样") : qsTr("当前序列帧")
    signal saved()
    title: qsTr("复制、插入与替换"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(960, parent.width - 32); height: Math.min(900, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirmed) confirmed.checked = false; localError = "" }
    function chooseSource() {
        offset.text = "0"; length.text = selected.id ? String(Number(selected.last) - Number(selected.first)) : "0"
        track.currentIndex = targetTracks.findIndex(function(item) { return item.id === selected.parentId })
        rippleIds = []; target.currentIndex = -1; invalidate()
    }
    function showAssembly(value) {
        baseline = value; report = projects.editSequenceAssemblyItems(value); stale = !report.ready
        action.currentIndex = 0; source.currentIndex = (report.items || []).length ? 0 : -1
        position.text = "0"; preserve.checked = true; chooseSource(); localError = report.error || ""; open()
    }
    function refresh() { showAssembly(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")) }
    function chooseRipple(id) {
        rippleIds = rippleIds.indexOf(id) >= 0 ? rippleIds.filter(function(value) { return value !== id }) : rippleIds.concat([id]); invalidate()
    }
    function values() {
        return {operation:operation, sourceId:selected.id || "", targetTrackId:selectedTrack.id || "",
            targetId:operation === "replace" ? ((targets[target.currentIndex] || {}).id || "") : "",
            sourceOffset:offset.text, length:length.text, position:operation === "replace" ? "0" : position.text,
            preserveDuration:operation === "replace" && preserve.checked, rippleIds:operation === "insert" ? rippleIds : []}
    }
    function preview() { confirmed.checked = false; impact = projects.previewEditSequenceAssembly(baseline, values()); localError = impact.error || "" }
    function applyAssembly() {
        if (!editable || !impact.canApply || !confirmed.checked) { localError = qsTr("请先预览影响并确认操作。"); return }
        if (!projects.applyEditSequenceAssembly(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
        refresh(); localError = qsTr("已保存，可从剪辑历史整体撤销。"); saved()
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
                text: qsTr("从已有片段选择播放区间，复制到指定位置、插入让位、覆盖区间或替换另一片段。新素材可先通过来源检查加入剪辑。先核对影响，再确认写入。") }
            Label { text: qsTr("操作") }
            ComboBox { id: action; objectName: "sequenceAssemblyAction"; Layout.fillWidth: true; textRole: "label"; Accessible.name: qsTr("片段组装操作")
                model: [{key:"copy",label:qsTr("复制到指定位置")}, {key:"insert",label:qsTr("插入并让位")}, {key:"overwrite",label:qsTr("覆盖目标区间")}, {key:"replace",label:qsTr("替换目标片段")}]
                enabled: dialog.editable; onCurrentIndexChanged: dialog.invalidate() }
            Label { text: qsTr("来源片段") }
            ComboBox { id: source; objectName: "sequenceAssemblySource"; Layout.fillWidth: true; textRole: "label"; Accessible.name: qsTr("组装来源片段")
                model: dialog.report.items || []; enabled: dialog.editable; onActivated: dialog.chooseSource() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.selected.id ? qsTr("来源当前范围：%1 至 %2（出点不含）。下方偏移从该片段播放起点计数，单位：%3。").arg(dialog.selected.first).arg(dialog.selected.last).arg(dialog.unit)
                    : qsTr("请先向剪辑加入画面、声音或图形内容。") }
            Label { text: qsTr("来源区间偏移") }
            TextField { id: offset; objectName: "sequenceAssemblyOffset"; Layout.fillWidth: true; Accessible.name: qsTr("来源区间偏移，") + dialog.unit
                enabled: dialog.editable; onTextChanged: dialog.invalidate() }
            Label { text: qsTr("使用长度") }
            TextField { id: length; objectName: "sequenceAssemblyLength"; Layout.fillWidth: true; Accessible.name: qsTr("来源区间长度，") + dialog.unit
                enabled: dialog.editable; onTextChanged: dialog.invalidate() }
            Label { text: qsTr("目标轨道") }
            ComboBox { id: track; objectName: "sequenceAssemblyTrack"; Layout.fillWidth: true; textRole: "label"; Accessible.name: qsTr("组装目标轨道")
                model: dialog.targetTracks; enabled: dialog.editable; onCurrentIndexChanged: { dialog.rippleIds = []; target.currentIndex = -1; dialog.invalidate() } }
            Label { visible: dialog.operation !== "replace"; text: qsTr("放入位置：") + dialog.unit }
            TextField { id: position; objectName: "sequenceAssemblyPosition"; Layout.fillWidth: true; Accessible.name: qsTr("放入位置，") + dialog.unit
                visible: dialog.operation !== "replace"; enabled: dialog.editable; onTextChanged: dialog.invalidate() }
            Label { visible: dialog.operation === "replace"; text: qsTr("被替换片段") }
            ComboBox { id: target; objectName: "sequenceAssemblyTarget"; Layout.fillWidth: true; textRole: "label"; Accessible.name: qsTr("被替换的目标片段")
                visible: dialog.operation === "replace"; model: dialog.targets; enabled: dialog.editable; onCurrentIndexChanged: dialog.invalidate() }
            CheckBox { id: preserve; objectName: "sequenceAssemblyPreserve"; Layout.fillWidth: true; visible: dialog.operation === "replace"
                text: qsTr("保留目标当前时长（来源选区须足够长）"); Accessible.name: text; enabled: dialog.editable; onCheckedChanged: dialog.invalidate()
                contentItem: Label { text: parent.text; wrapMode: Text.Wrap; leftPadding: 40 } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: dialog.operation === "insert"
                text: qsTr("目标轨道会让位。可选择其他轨道或字幕关联同时让位；未选中的内容和时间标记保持原位。锁定内容受到影响时整次拒绝。") }
            ListView {
                id: ripple; objectName: "sequenceAssemblyRipple"; Layout.fillWidth: true; Layout.preferredHeight: 150; visible: dialog.operation === "insert"
                model: dialog.rippleChoices; activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("同时让位的轨道与字幕关联")
                clip: true; boundsBehavior: Flickable.StopAtBounds; ScrollBar.vertical: ScrollBar {}
                Keys.onSpacePressed: if (currentIndex >= 0) dialog.chooseRipple(model[currentIndex].id)
                delegate: ItemDelegate {
                    id: scope; required property var modelData; required property int index; width: ripple.width
                    checkable: true; checked: dialog.rippleIds.indexOf(modelData.id) >= 0; highlighted: ListView.isCurrentItem
                    Accessible.name: (checked ? qsTr("已选择；") : qsTr("未选择；")) + modelData.label + (modelData.locked ? qsTr("；已锁定") : "")
                    background: Rectangle { color: scope.highlighted || scope.checked ? "#4B4233" : "#27292D"; border.color: scope.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: scope.Accessible.name; color: "#ECEDEF"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                    onClicked: { ripple.currentIndex = index; dialog.chooseRipple(modelData.id) }
                }
            }
            Button { objectName: "previewSequenceAssembly"; text: qsTr("预览操作影响"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.selected.id) && Boolean(dialog.selectedTrack.id); onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: Boolean(dialog.impact.ready); text: (dialog.impact.notices || []).join("\n") }
            ListView {
                id: differences; objectName: "sequenceAssemblyDifferences"; Layout.fillWidth: true; Layout.preferredHeight: 210
                visible: Boolean(dialog.impact.ready); model: dialog.impact.changes || []; clip: true; boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("片段组装差异列表"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: row; required property var modelData; required property int index; width: differences.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；操作后：") + modelData.after
                    background: Rectangle { color: row.highlighted ? "#4B4233" : "#27292D"; border.color: row.highlighted || row.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: row.Accessible.name; color: "#ECEDEF"; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                    onClicked: differences.currentIndex = index
                }
            }
            CheckBox { id: confirmed; objectName: "confirmSequenceAssembly"; Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                text: qsTr("已核对覆盖／让位范围、来源、分组和字幕影响"); Accessible.name: text
                contentItem: Label { text: parent.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; leftPadding: 40 } }
            Button { objectName: "applySequenceAssembly"; text: qsTr("确认应用"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirmed.checked; onClicked: dialog.applyAssembly() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取；旧预览不能写入。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceAssembly"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
