import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceFineEditDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property var rippleIds: []
    property bool stale: false
    property string localError: ""
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    readonly property var selected: (report.items || [])[clip.currentIndex] || ({})
    readonly property var action: operation.model[operation.currentIndex] || ({})
    readonly property bool deleting: action.key === "delete" || action.key === "ripple-delete"
    readonly property bool hasEdge: ["trim", "ripple-trim", "roll"].indexOf(action.key) >= 0
    readonly property bool rippling: String(action.key || "").indexOf("ripple-") === 0
    readonly property var rippleChoices: (report.ripple || []).filter(function(item) { return item.id !== selected.parentId })
    signal saved()
    title: qsTr("精细裁剪"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(960, parent.width - 32); height: Math.min(900, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirm) confirm.checked = false; localError = "" }
    function chooseClip() { rippleIds = []; mode.currentIndex = selected.kind === "audio" ? 3 : 0; delta.text = "1"; invalidate() }
    function showEditor(value) {
        baseline = value; report = projects.editSequenceAssemblyItems(value); stale = !report.ready
        clip.currentIndex = (report.items || []).length ? 0 : -1; operation.currentIndex = 0; edge.currentIndex = 1
        chooseClip(); localError = report.error || ""; open()
    }
    function refresh() { showEditor(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")) }
    function chooseRipple(id, checked) {
        rippleIds = checked ? (rippleIds.indexOf(id) < 0 ? rippleIds.concat([id]) : rippleIds) : rippleIds.filter(function(value) { return value !== id }); invalidate()
    }
    function values() {
        return {operation:action.key || "", clipId:selected.id || "", edge:hasEdge ? (edge.currentIndex ? "out" : "in") : "",
            delta:deleting ? "0" : delta.text, mode:deleting ? "frames" : (mode.model[mode.currentIndex] || {}).key || "frames",
            rippleIds:rippling ? rippleIds : []}
    }
    function preview() { confirm.checked = false; impact = projects.previewEditSequenceFineEdit(baseline, values()); localError = impact.error || "" }
    function applyEdit() {
        if (!editable || !impact.canApply || !confirm.checked) { localError = qsTr("请先预览全部影响并确认。"); return }
        if (!projects.applyEditSequenceFineEdit(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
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
        ColumnLayout { width: scroll.availableWidth; spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("先选择片段和操作，预览全部受影响内容，再确认写入。延长和滑移使用原件中实际存在的余量；来源不足、片段变空、锁定或画面碰撞时整次拒绝。") }
            Label { text: qsTr("操作") }
            ComboBox { id: operation; objectName: "sequenceFineEditOperation"; Layout.fillWidth: true; textRole: "label"; enabled: dialog.editable
                Accessible.name: qsTr("精剪操作"); onCurrentIndexChanged: dialog.invalidate()
                model: [{key:"trim",label:qsTr("普通裁剪"),help:qsTr("改变入点或出点，其他内容保持原位。")},
                    {key:"ripple-trim",label:qsTr("涟漪裁剪"),help:qsTr("保持所选片段放入起点，按时长变化让其他内容让位或合拢。")},
                    {key:"roll",label:qsTr("滚动剪辑"),help:qsTr("移动与同轨相邻片段的公共切点，两段总区间不变。")},
                    {key:"slip",label:qsTr("滑移剪辑"),help:qsTr("位置和时长不变，只改变片段读取的来源内容；正数读取更晚内容。")},
                    {key:"slide",label:qsTr("滑动剪辑"),help:qsTr("移动中间片段并保留其内容和时长，同时调整前后相邻片段；需要两侧精确相邻。")},
                    {key:"delete",label:qsTr("删除片段并留空"),help:qsTr("只删除所选实例，其他内容保持原位，素材原件保留。")},
                    {key:"ripple-delete",label:qsTr("涟漪删除"),help:qsTr("删除所选片段，同时从目标轨及所选范围删除对应区间并合拢。")}] }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: dialog.action.help || "" }
            Label { text: qsTr("片段") }
            ComboBox { id: clip; objectName: "sequenceFineEditClip"; Layout.fillWidth: true; textRole: "label"; model: dialog.report.items || []
                enabled: dialog.editable; Accessible.name: qsTr("精剪片段"); onActivated: dialog.chooseClip() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.selected.id ? qsTr("当前范围 %1–%2（出点不含），单位：%3。%4").arg(dialog.selected.first).arg(dialog.selected.last)
                    .arg(dialog.selected.kind === "audio" ? qsTr("48 kHz 采样") : qsTr("序列帧")).arg(dialog.selected.locked ? qsTr("所选内容已锁定。") : "") : qsTr("请先加入片段。") }
            Label { visible: dialog.hasEdge; text: qsTr("调整边界") }
            ComboBox { id: edge; objectName: "sequenceFineEditEdge"; Layout.fillWidth: true; visible: dialog.hasEdge; enabled: dialog.editable
                model: [qsTr("入点"), qsTr("出点")]; Accessible.name: qsTr("调整入点或出点"); onCurrentIndexChanged: dialog.invalidate() }
            Label { visible: !dialog.deleting; text: qsTr("位移单位") }
            ComboBox { id: mode; objectName: "sequenceFineEditMode"; Layout.fillWidth: true; visible: !dialog.deleting; enabled: dialog.editable; textRole: "label"
                Accessible.name: qsTr("精剪位移格式"); onCurrentIndexChanged: dialog.invalidate()
                model: [{key:"frames",label:qsTr("序列帧数")}, {key:"ndf",label:qsTr("时间码 NDF")}, {key:"df",label:qsTr("时间码 DF（仅支持相应帧率）")}, {key:"samples",label:qsTr("48 kHz 采样（仅声音）")}] }
            Label { visible: !dialog.deleting; text: qsTr("位移，负数向前、正数向后") }
            TextField { id: delta; objectName: "sequenceFineEditDelta"; Layout.fillWidth: true; visible: !dialog.deleting; enabled: dialog.editable
                Accessible.name: qsTr("精剪位移，支持负数"); placeholderText: qsTr("例如 5、-5 或 -00:00:00:05"); onTextChanged: dialog.invalidate() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: dialog.rippling
                text: qsTr("目标轨自动包含。下列选中轨道或字幕会共同让位／合拢，区间内的其他内容也会受到裁切；未选内容和绝对标记保持。") }
            ListView { id: scope; objectName: "sequenceFineEditScope"; Layout.fillWidth: true; Layout.preferredHeight: 150; visible: dialog.rippling
                model: dialog.rippleChoices; clip: true; boundsBehavior: Flickable.StopAtBounds; enabled: dialog.editable
                activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("涟漪共同调整范围"); ScrollBar.vertical: ScrollBar {}
                Keys.onSpacePressed: { var item = model[currentIndex]; if (item && dialog.editable) dialog.chooseRipple(item.id, dialog.rippleIds.indexOf(item.id) < 0) }
                delegate: CheckDelegate { id: choice; required property var modelData; required property int index; width: scope.width
                    checked: dialog.rippleIds.indexOf(modelData.id) >= 0; text: modelData.label + (modelData.locked ? qsTr(" · 已锁定") : ""); Accessible.name: text
                    background: Rectangle { color: choice.checked || choice.highlighted ? "#4B4233" : "#27292D"; border.color: choice.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: choice.text; color: "#ECEDEF"; wrapMode: Text.Wrap; textFormat: Text.PlainText; rightPadding: 48 }
                    onClicked: { scope.currentIndex = index; dialog.chooseRipple(modelData.id, checked) }
                }
            }
            Button { objectName: "previewSequenceFineEdit"; text: qsTr("预览精剪影响"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.selected.id); onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: Boolean(dialog.impact.ready); text: (dialog.impact.notices || []).join("\n") }
            ListView { id: differences; objectName: "sequenceFineEditDifferences"; Layout.fillWidth: true; Layout.preferredHeight: 210; visible: Boolean(dialog.impact.ready)
                model: dialog.impact.changes || []; clip: true; boundsBehavior: Flickable.StopAtBounds; activeFocusOnTab: true; keyNavigationEnabled: true
                Accessible.name: qsTr("精剪逐项差异"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { id: row; required property var modelData; required property int index; width: differences.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；操作后：") + modelData.after
                    background: Rectangle { color: row.highlighted ? "#4B4233" : "#27292D"; border.color: row.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: row.Accessible.name; color: "#ECEDEF"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                    onClicked: differences.currentIndex = index
                }
            }
            CheckBox { id: confirm; objectName: "confirmSequenceFineEdit"; Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                text: qsTr("已核对相邻内容、来源余量、涟漪范围和字幕影响"); Accessible.name: text
                contentItem: Label { text: parent.text; wrapMode: Text.Wrap; textFormat: Text.PlainText; leftPadding: 40 } }
            Button { objectName: "applySequenceFineEdit"; text: qsTr("确认应用精剪"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.applyEdit() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取后预览；旧结果不能写入。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceFineEdit"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
