import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceProductionDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property string recordId: ""
    property string targetKey: ""
    property string statusKey: "not_started"
    property var replacementKeys: []
    property string localError: ""
    property bool stale: false
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    readonly property var selected: (report.records || []).find(function(row) { return row.id === recordId }) || ({})
    readonly property var shownRecords: (report.records || []).filter(function(row) {
        if (filter.currentIndex === 1 && row.status !== "needs_shot") return false
        if (filter.currentIndex === 2 && row.status !== "complete") return false
        if (filter.currentIndex === 3 && !row.needsReview) return false
        return (row.label + " " + row.note).toLowerCase().indexOf(search.text.toLowerCase()) >= 0
    })
    readonly property var materials: {
        var result = (report.materials || []).slice()
        for (var item of selected.replacements || []) if (!result.some(function(row) { return row.key === item.key }))
            result.push({key:item.key,label:item.name + qsTr("（原登记缺失，可取消）"),rights:"unknown"})
        return result
    }
    signal saved()
    title: qsTr("场次与镜头制作状态"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(940, parent.width - 32); height: Math.min(920, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A6ABB3"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirm) confirm.checked = false; localError = "" }
    function resetEditor() {
        recordId = ""; targetKey = (report.targets || []).length ? report.targets[0].key : ""
        statusKey = "not_started"; note.text = ""; replacementKeys = []; invalidate()
    }
    function selectRecord(id) {
        recordId = id; targetKey = selected.targetKey || ""; statusKey = selected.status || "not_started"
        note.text = selected.note || ""; replacementKeys = (selected.replacements || []).map(function(item) { return item.key }); invalidate()
    }
    function showProduction(value) {
        baseline = value; report = projects.editSequenceProduction(value); stale = !report.ready
        filter.currentIndex = 0; search.text = ""; resetEditor(); localError = report.error || ""; open()
    }
    function refresh() { showProduction(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")) }
    function chooseMaterial(key) {
        replacementKeys = replacementKeys.indexOf(key) >= 0 ? replacementKeys.filter(function(value) { return value !== key }) : replacementKeys.concat([key]); invalidate()
    }
    function values(remove) { return {operation:remove ? "remove" : "save", targetKey:remove ? "" : targetKey,
        status:remove ? "" : statusKey, note:remove ? "" : note.text, replacementKeys:remove ? [] : replacementKeys} }
    function preview(remove) {
        confirm.checked = false; var request = values(remove)
        impact = projects.previewEditSequenceProduction(baseline, recordId, request)
        if (impact.ready) impact = Object.assign({}, impact, {request:request})
        localError = impact.error || ""
    }
    function apply() {
        if (!editable || !impact.canApply || !confirm.checked) return
        if (!projects.applyEditSequenceProduction(baseline, recordId, impact.request, impact.confirmation || "")) { localError = projects.errorMessage; return }
        refresh(); localError = qsTr("已保存，可从剪辑历史撤销。"); saved()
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
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("各剪辑版本分别记录进度；场次与镜头独立标记。完成表示你已核对，剪辑内容或来源改变后会提示复核。替代素材仅作备选登记，实际替换请使用片段替换操作。") }
            Label { Layout.fillWidth: true; text: qsTr("待补镜头：%1　已标完成且依据未变：%2　需复核：%3").arg(dialog.report.needsShot || 0).arg(dialog.report.completed || 0).arg(dialog.report.needsReview || 0) }
            TextField { id: search; objectName: "sequenceProductionSearch"; Layout.fillWidth: true; Accessible.name: qsTr("查找制作状态"); placeholderText: qsTr("查找场次、镜头或说明") }
            ComboBox { id: filter; objectName: "sequenceProductionFilter"; Layout.fillWidth: true; model: [qsTr("全部状态"),qsTr("待补镜头"),qsTr("标记完成"),qsTr("需要复核")]; Accessible.name: qsTr("筛选制作状态") }
            ListView { id: recordList; objectName: "sequenceProductionRecords"; Layout.fillWidth: true; Layout.preferredHeight: 175
                model: dialog.shownRecords; clip: true; activeFocusOnTab: true; keyNavigationEnabled: true; boundsBehavior: Flickable.StopAtBounds
                onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(recordList)
                Accessible.name: qsTr("制作状态记录，Enter 编辑"); ScrollBar.vertical: ScrollBar {}
                Keys.onReturnPressed: if (model[currentIndex]) dialog.selectRecord(model[currentIndex].id)
                Keys.onEnterPressed: if (model[currentIndex]) dialog.selectRecord(model[currentIndex].id)
                delegate: ItemDelegate { id: recordRow; required property var modelData; required property int index; width: recordList.width; highlighted: ListView.isCurrentItem
                    text: modelData.label + " · " + modelData.statusName + (modelData.needsReview ? qsTr(" · 需复核") : ""); Accessible.name: text
                    background: Rectangle { color: recordRow.highlighted ? "#4B4233" : "#27292D"; border.color: recordRow.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: recordRow.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#ECEDEF" }
                    onClicked: { recordList.currentIndex = index; dialog.selectRecord(modelData.id) } }
            }
            Button { objectName: "newSequenceProduction"; text: qsTr("新建状态"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.resetEditor() }
            ComboBox { id: target; objectName: "sequenceProductionTarget"; Layout.fillWidth: true; model: dialog.report.targets || []; textRole: "label"
                currentIndex: (dialog.report.targets || []).findIndex(function(item) { return item.key === dialog.targetKey })
                enabled: dialog.editable && dialog.recordId.length === 0; Accessible.name: qsTr("场次或镜头")
                onActivated: { dialog.targetKey = (model[currentIndex] || {}).key || ""; dialog.invalidate() } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.selected.message || qsTr("未选择已有记录，可为本集场次或镜头创建状态。"); color: "#E6BD74" }
            ComboBox { id: status; objectName: "sequenceProductionStatus"; Layout.fillWidth: true; textRole: "label"; enabled: dialog.editable; Accessible.name: qsTr("剪辑进度")
                model: [{key:"not_started",label:qsTr("未开始")},{key:"in_progress",label:qsTr("剪辑中")},{key:"needs_shot",label:qsTr("待补镜头")},{key:"complete",label:qsTr("剪辑完成（人工确认）")}]
                currentIndex: model.findIndex(function(item) { return item.key === dialog.statusKey })
                onActivated: { dialog.statusKey = (model[currentIndex] || {}).key || "not_started"; dialog.invalidate() } }
            TextArea { id: note; objectName: "sequenceProductionNote"; Layout.fillWidth: true; Layout.preferredHeight: 100; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                enabled: dialog.editable; Accessible.name: qsTr("制作状态说明"); placeholderText: qsTr("记录待补内容、替代方案或完成依据"); onTextChanged: dialog.invalidate()
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab) {
                        FocusNavigation.advance(note, event.key === Qt.Key_Tab && !(event.modifiers & Qt.ShiftModifier)); event.accepted = true
                    }
                } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("替代素材（可多选）。这里只登记作品中已有的素材，不检查文件存在、可播放性或使用权利。缺失的旧登记仍可取消选择。") }
            ListView { id: materialList; objectName: "sequenceProductionMaterials"; Layout.fillWidth: true; Layout.preferredHeight: 170; model: dialog.materials
                clip: true; activeFocusOnTab: true; keyNavigationEnabled: true; boundsBehavior: Flickable.StopAtBounds
                onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(materialList)
                Accessible.name: qsTr("替代素材，空格切换"); ScrollBar.vertical: ScrollBar {}
                Keys.onSpacePressed: if (model[currentIndex] && dialog.editable) dialog.chooseMaterial(model[currentIndex].key)
                delegate: CheckDelegate { id: materialRow; required property var modelData; required property int index; width: materialList.width
                    enabled: dialog.editable; highlighted: ListView.isCurrentItem; checked: dialog.replacementKeys.indexOf(modelData.key) >= 0
                    text: modelData.label; Accessible.name: text; onClicked: { materialList.currentIndex = index; dialog.chooseMaterial(modelData.key) }
                    background: Rectangle { color: materialRow.highlighted ? "#4B4233" : "#27292D"; border.color: materialRow.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: materialRow.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; rightPadding: 40; color: "#ECEDEF" } }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: (dialog.selected.replacements || []).map(function(item) { return item.name + "：" + item.message }).join("\n") }
            RowLayout {
                Button { objectName: "previewSequenceProduction"; text: qsTr("预览状态变更"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.preview(false) }
                Button { objectName: "removeSequenceProduction"; text: qsTr("预览删除记录"); Accessible.name: text; enabled: dialog.editable && dialog.recordId.length > 0; onClicked: dialog.preview(true) }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: (dialog.impact.notices || []).join("\n") }
            ListView { id: differences; objectName: "sequenceProductionDifferences"; Layout.fillWidth: true; Layout.preferredHeight: 180; visible: Boolean(dialog.impact.ready)
                model: dialog.impact.changes || []; clip: true; activeFocusOnTab: true; keyNavigationEnabled: true; boundsBehavior: Flickable.StopAtBounds
                onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(differences)
                Accessible.name: qsTr("制作状态逐项差异"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { id: row; required property var modelData; required property int index; width: differences.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；操作后：") + modelData.after
                    background: Rectangle { color: row.highlighted ? "#4B4233" : "#27292D"; border.color: row.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: row.Accessible.name; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#ECEDEF" }
                    onClicked: differences.currentIndex = index }
            }
            CheckBox { id: confirm; objectName: "confirmSequenceProduction"; Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                text: qsTr("已核对场次／镜头、进度及替代素材登记"); Accessible.name: text
                contentItem: Label { text: parent.text; wrapMode: Text.Wrap; textFormat: Text.PlainText; leftPadding: 40 } }
            Button { objectName: "applySequenceProduction"; text: qsTr("确认应用"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.apply() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("作品已变化，请重新读取并核对。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceProduction"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
