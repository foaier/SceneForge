import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceGroupsDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var selectedMembers: []
    property bool stale: false
    property bool dirty: false
    property string localError: ""
    property var reusePreview: ({})
    readonly property var selectedGroup: groupChoice.currentIndex > 0 ? (report.groups || [])[groupChoice.currentIndex - 1] || ({}) : ({})
    readonly property bool editable: !stale && Boolean(report.ready) && !projects.audioIoBusy
    readonly property var kinds: [{key:"custom",label:qsTr("自定义")}, {key:"character",label:qsTr("角色")}, {key:"scene",label:qsTr("场次")},
        {key:"shot",label:qsTr("镜头")}, {key:"continuous",label:qsTr("连续片段")}, {key:"overlay",label:qsTr("叠加元素")}]
    signal saved()
    title: qsTr("分组与内容复用")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(980, parent.width - 32); height: Math.min(850, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showGroups(value) { baseline = value; stale = false; localError = ""; load(""); open() }
    function load(id) {
        report = projects.editSequenceGroups(baseline); localError = report.error || ""
        groupChoice.model = [qsTr("新建分组")].concat((report.groups || []).map(function(g) { return g.name + qsTr(" · %1 项").arg(g.memberIds.length) }))
        groupChoice.currentIndex = Math.max(0, (report.groups || []).findIndex(function(g) { return g.id === id }) + 1)
        reuseChoice.model = report.reusable || []; reuseChoice.currentIndex = reuseChoice.count ? 0 : -1
        loadGroup(); resetReuse()
    }
    function loadReferences(id) {
        var kind = kinds[kindChoice.currentIndex].key
        var values = [{id:"",name:qsTr("不绑定来源")}].concat((report.references || []).filter(function(r) { return r.kind === kind }))
        if (id && !values.some(function(r) { return r.id === id })) values.push({id:id,name:qsTr("原来源已缺失")})
        sourceChoice.model = values; sourceChoice.currentIndex = Math.max(0, values.findIndex(function(r) { return r.id === id }))
    }
    function loadGroup() {
        groupName.text = selectedGroup.name || ""
        kindChoice.currentIndex = Math.max(0, kinds.findIndex(function(k) { return k.key === dialog.selectedGroup.kind }))
        loadReferences(selectedGroup.sourceId || "")
        selectedMembers = (selectedGroup.memberIds || []).slice(); groupConfirm.checked = false; dirty = false
    }
    function edit() { dirty = true; groupConfirm.checked = false; resetReuse() }
    function setMember(id, checked) {
        var values = selectedMembers.filter(function(member) { return member !== id })
        if (checked) values.push(id)
        selectedMembers = values; edit()
    }
    function resetReuse() { reusePreview = ({}); reuseConfirm.checked = false }
    function refresh(id) { baseline = projects.editSequenceSnapshot((baseline.sequence || {}).versionId || ""); stale = false; load(id || "") }
    function save() {
        var id = selectedGroup.id || "", previousIds = (report.groups || []).map(function(g) { return g.id })
        var values = {name:groupName.text, kind:kinds[kindChoice.currentIndex].key,
            sourceId:sourceChoice.model[sourceChoice.currentIndex].id, memberIds:selectedMembers}
        if (!projects.saveEditSequenceGroup(baseline, id, values, groupConfirm.checked)) { localError = projects.errorMessage; return }
        baseline = projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")
        if (!id) {
            var created = (baseline.sequence.groups || []).find(function(g) { return previousIds.indexOf(g.id) < 0 })
            id = created ? created.id : ""
        }
        stale = false; load(id); saved()
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; dialog.resetReuse(); groupConfirm.checked = false } }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() { if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close() }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    onClosed: removal.close()
    contentItem: ScrollView {
        id: scroll; contentWidth: availableWidth; clip: true
        ColumnLayout {
            width: scroll.availableWidth; spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("分组只组织所选内容。复用会复制到独立轨道，保留素材及相对位置；各版本的单元实例独立编辑。") }
            ComboBox { id: groupChoice; objectName: "sequenceGroupChoice"; Layout.fillWidth: true; Accessible.name: qsTr("选择分组")
                enabled: dialog.editable && !dialog.dirty; onActivated: dialog.loadGroup() }
            TextField { id: groupName; objectName: "sequenceGroupName"; Layout.fillWidth: true; maximumLength: 200; Accessible.name: qsTr("分组名称")
                placeholderText: Accessible.name; enabled: dialog.editable; onTextEdited: dialog.edit() }
            ComboBox { id: kindChoice; objectName: "sequenceGroupKind"; model: dialog.kinds; textRole: "label"; Layout.fillWidth: true
                Accessible.name: qsTr("分组类型"); enabled: dialog.editable; onActivated: { dialog.loadReferences(""); dialog.edit() } }
            ComboBox { id: sourceChoice; objectName: "sequenceGroupSource"; textRole: "name"; Layout.fillWidth: true
                Accessible.name: qsTr("分组关联的角色、场次或镜头"); enabled: dialog.editable; onActivated: dialog.edit() }
            Flow {
                Layout.fillWidth: true; spacing: 8
                Button { objectName: "selectRelatedGroupMembers"; text: qsTr("选择此来源的关联内容"); Accessible.name: text
                    enabled: dialog.editable && sourceChoice.currentIndex > 0
                    onClicked: {
                        var source = sourceChoice.model[sourceChoice.currentIndex], kind = dialog.kinds[kindChoice.currentIndex].key
                        dialog.selectedMembers = dialog.report.members.filter(function(m) {
                            return m.origins.some(function(o) { return o.kind === kind && o.id === source.id })
                        }).map(function(m) { return m.id }); dialog.edit()
                    } }
                Button { objectName: "selectAllGroupMembers"; text: qsTr("全选"); Accessible.name: text; enabled: dialog.editable
                    onClicked: { dialog.selectedMembers = dialog.report.members.map(function(m) { return m.id }); dialog.edit() } }
                Button { text: qsTr("清空选择"); Accessible.name: text; enabled: dialog.editable
                    onClicked: { dialog.selectedMembers = []; dialog.edit() } }
            }
            Label { text: qsTr("成员 %1 / %2（可属于多个分组）").arg(dialog.selectedMembers.length).arg((dialog.report.members || []).length) }
            ListView {
                id: members; objectName: "sequenceGroupMembers"; Layout.fillWidth: true; Layout.preferredHeight: 180
                clip: true; model: dialog.report.members || []; ScrollBar.vertical: ScrollBar {}
                delegate: CheckBox {
                    required property var modelData; width: members.width; text: modelData.name; Accessible.name: text
                    objectName: "sequenceGroupMember_" + modelData.id; enabled: dialog.editable
                    checked: dialog.selectedMembers.indexOf(modelData.id) >= 0
                    onToggled: dialog.setMember(modelData.id, checked)
                }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("本次仅修改：%1。\n同一单元的现有使用位置：\n%2").arg((dialog.baseline.sequence || {}).name || "")
                    .arg((dialog.selectedGroup.uses || []).map(function(u) { return (u.episodeTitle || "") + " · " + (u.language || "") + " · " + u.versionName + " · " + u.groupName + qsTr("（%1 项）").arg(u.members) }).join("\n") || qsTr("新建单元，尚无其他使用位置")) }
            CheckBox { id: groupConfirm; objectName: "confirmSequenceGroupScope"; text: qsTr("已核对成员和关联版本，本次仅保存当前分组")
                Accessible.name: text; enabled: dialog.editable }
            Flow {
                Layout.fillWidth: true; spacing: 8
                Button { objectName: "saveSequenceGroup"; text: qsTr("保存分组"); Accessible.name: text; enabled: dialog.editable && groupConfirm.checked; onClicked: dialog.save() }
                Button { objectName: "removeSequenceGroup"; text: qsTr("解散分组…"); Accessible.name: text
                    enabled: dialog.editable && !dialog.dirty && Boolean(dialog.selectedGroup.id); onClicked: removal.open() }
            }
            Label { text: qsTr("复用已有内容单元"); font.bold: true }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("可选择本作品其他分集和语言版本。保留原来源及原语言，不自动翻译、换配音或确认字幕；先预览来源和目标的差异，再确认复制。") }
            ComboBox { id: reuseChoice; objectName: "sequenceReuseChoice"; Layout.fillWidth: true; textRole: "label"; Accessible.name: qsTr("复用来源版本与分组")
                enabled: dialog.editable && !dialog.dirty; onActivated: dialog.resetReuse() }
            TextField { id: reuseFrame; objectName: "sequenceReuseFrame"; Layout.fillWidth: true; text: "0"; Accessible.name: qsTr("复用到当前版本的起始帧")
                enabled: dialog.editable && !dialog.dirty; onTextChanged: dialog.resetReuse() }
            Button { objectName: "previewSequenceReuse"; text: qsTr("预览复用影响"); Accessible.name: text
                enabled: dialog.editable && !dialog.dirty && reuseChoice.currentIndex >= 0
                onClicked: {
                    var source = reuseChoice.model[reuseChoice.currentIndex]
                    dialog.reusePreview = dialog.projects.previewReuseEditSequenceGroup(dialog.baseline, source.versionId, source.groupId, reuseFrame.text)
                    reuseConfirm.checked = false
                } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.reusePreview.error || (dialog.reusePreview.notices || []).join("\n") }
            Label { visible: Boolean(dialog.reusePreview.ready); text: qsTr("复用差异 %1 项").arg((dialog.reusePreview.changes || []).length) }
            ListView {
                id: reuseDifferences; objectName: "sequenceReuseDifferences"; Layout.fillWidth: true; Layout.preferredHeight: 200
                visible: Boolean(dialog.reusePreview.ready); clip: true; spacing: 6; activeFocusOnTab: true
                model: dialog.reusePreview.changes || []; Accessible.name: qsTr("内容复用差异列表"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    required property var modelData
                    width: reuseDifferences.width; height: differenceText.implicitHeight + 20
                    Accessible.name: modelData.field + qsTr("；当前：") + modelData.before + qsTr("；复用后：") + modelData.after
                    contentItem: Label { id: differenceText; textFormat: Text.PlainText; wrapMode: Text.Wrap
                        text: modelData.field + "\n" + qsTr("当前：%1\n复用后：%2").arg(modelData.before).arg(modelData.after) }
                    onClicked: forceActiveFocus()
                }
            }
            CheckBox { id: reuseConfirm; objectName: "confirmSequenceReuse"; text: qsTr("已核对新增轨道、范围和版本，仅应用到当前版本")
                Accessible.name: text; enabled: dialog.editable && Boolean(dialog.reusePreview.ready) }
            Button { objectName: "applySequenceReuse"; text: qsTr("确认复用"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.reusePreview.ready) && reuseConfirm.checked
                onClicked: {
                    var source = reuseChoice.model[reuseChoice.currentIndex]
                    if (dialog.projects.applyReuseEditSequenceGroup(dialog.baseline, source.versionId, source.groupId, reuseFrame.text, true)) { dialog.refresh(); dialog.saved() }
                    else dialog.localError = dialog.projects.errorMessage
                } }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#FFB4A9"
                text: dialog.stale ? qsTr("作品已变化，请重新读取后操作。当前草稿未写入。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceGroups"; text: dialog.dirty ? qsTr("放弃草稿并重新读取") : qsTr("重新读取"); Accessible.name: text
            enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh(dialog.selectedGroup.id || "") }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
    Dialog {
        id: removal; objectName: "removeSequenceGroupDialog"; modal: true; parent: dialog.parent; anchors.centerIn: parent
        title: qsTr("解散分组"); width: Math.min(440, parent.width - 32); palette: dialog.palette
        implicitHeight: 220
        contentItem: Label { text: qsTr("仅解散当前分组。片段、字幕关联和其他版本保留，可从剪辑历史撤销。"); wrapMode: Text.Wrap }
        footer: DialogButtonBox {
            Button { text: qsTr("取消"); onClicked: removal.close() }
            Button { objectName: "confirmRemoveSequenceGroup"; text: qsTr("解散"); enabled: dialog.editable
                onClicked: {
                    if (dialog.projects.removeEditSequenceGroup(dialog.baseline, dialog.selectedGroup.id, true)) { removal.close(); dialog.refresh(); dialog.saved() }
                    else { removal.close(); dialog.localError = dialog.projects.errorMessage }
                } }
        }
    }
}
