import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceCutDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property bool stale: false
    property string localError: ""
    readonly property var selected: (report.items || [])[first.currentIndex] || ({})
    readonly property var following: (report.items || []).filter(function(item) { return item.parentId === selected.parentId && item.id !== selected.id })
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    readonly property string operation: (action.model[action.currentIndex] || {}).key || "split"
    signal saved()
    title: qsTr("拆分与拼接"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(920, parent.width - 32); height: Math.min(860, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirmed) confirmed.checked = false; localError = "" }
    function chooseFirst() { second.currentIndex = -1; position.text = selected.suggested || "0"; invalidate() }
    function showCut(value) {
        baseline = value; report = projects.editSequenceCutItems(value); stale = !report.ready
        first.currentIndex = (report.items || []).length ? 0 : -1; action.currentIndex = 0
        chooseFirst(); localError = report.error || ""; open()
    }
    function refresh() { showCut(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")) }
    function values() { return {operation:operation, firstId:selected.id || "", secondId:operation === "split" ? "" : ((following[second.currentIndex] || {}).id || ""), position:operation === "split" ? position.text : "0"} }
    function preview() { confirmed.checked = false; impact = projects.previewEditSequenceCut(baseline, values()); localError = impact.error || "" }
    function applyCut() {
        if (!editable || !impact.canApply || !confirmed.checked) { localError = qsTr("请先核对差异并确认操作。"); return }
        if (!projects.applyEditSequenceCut(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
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
                text: qsTr("拆分保留原来的播放内容；接续拼接把第二片段移至第一片段之后，并保留独立片段。同源选区合并只消除能够保持内容不变的切点。操作前须核对影响范围。") }
            Label { text: qsTr("操作") }
            ComboBox { id: action; objectName: "sequenceCutAction"; Layout.fillWidth: true; Accessible.name: qsTr("拆分或拼接操作"); textRole: "label"
                model: [{key:"split",label:qsTr("拆分片段")}, {key:"append",label:qsTr("接续拼接")}, {key:"merge",label:qsTr("合并连续同源选区")}]
                enabled: dialog.editable; onCurrentIndexChanged: dialog.invalidate() }
            Label { text: dialog.operation === "split" ? qsTr("待拆分片段") : qsTr("第一片段") }
            ComboBox { id: first; objectName: "sequenceCutFirst"; Layout.fillWidth: true; model: dialog.report.items || []; textRole: "label"
                Accessible.name: qsTr("第一片段"); enabled: dialog.editable; onActivated: dialog.chooseFirst() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.selected.id ? qsTr("当前范围：%1 至 %2（出点不包含），单位：%3。%4")
                    .arg(dialog.selected.first).arg(dialog.selected.last).arg(dialog.selected.kind === "audio" ? qsTr("序列 48 kHz 采样") : qsTr("序列帧"))
                    .arg(dialog.selected.locked ? qsTr("此片段或所属轨道已锁定，不能修改。") : "") : qsTr("当前版本没有可编辑片段。") }
            Label { visible: dialog.operation === "split"; text: dialog.selected.kind === "audio" ? qsTr("切点：序列采样位置（48 kHz）") : qsTr("切点：序列帧位置") }
            TextField { id: position; objectName: "sequenceCutPosition"; Layout.fillWidth: true; visible: dialog.operation === "split"
                Accessible.name: dialog.selected.kind === "audio" ? qsTr("声音切点，序列 48 kHz 采样") : qsTr("画面切点，序列帧")
                enabled: dialog.editable; onTextChanged: dialog.invalidate() }
            Label { visible: dialog.operation !== "split"; text: qsTr("第二片段（同一轨道）") }
            ComboBox { id: second; objectName: "sequenceCutSecond"; Layout.fillWidth: true; visible: dialog.operation !== "split"
                model: dialog.following; textRole: "label"; Accessible.name: qsTr("接在后面的第二片段"); enabled: dialog.editable
                onCurrentIndexChanged: dialog.invalidate() }
            Button { objectName: "previewSequenceCut"; text: qsTr("预览操作影响"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.selected.id); onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: Boolean(dialog.impact.ready)
                text: (dialog.impact.notices || []).join("\n") }
            ListView {
                id: differences; objectName: "sequenceCutDifferences"; Layout.fillWidth: true; Layout.preferredHeight: 210
                visible: Boolean(dialog.impact.ready); model: dialog.impact.changes || []; clip: true; boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("拆分拼接差异列表"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    id: row; required property var modelData; required property int index
                    width: differences.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；操作后：") + modelData.after
                    background: Rectangle { color: row.highlighted ? "#4B4233" : "#27292D"; border.color: row.highlighted || row.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: row.Accessible.name; color: "#ECEDEF"; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                    onClicked: differences.currentIndex = index
                }
            }
            CheckBox { id: confirmed; objectName: "confirmSequenceCut"; Layout.fillWidth: true
                text: qsTr("已检查片段、位置、分组和字幕映射影响"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                contentItem: Label { text: parent.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; leftPadding: 40 } }
            Button { objectName: "applySequenceCut"; text: qsTr("确认应用"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirmed.checked; onClicked: dialog.applyCut() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取；旧预览不能写入。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceCut"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
