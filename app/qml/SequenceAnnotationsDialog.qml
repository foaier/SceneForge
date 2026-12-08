import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog; objectName: "sequenceAnnotationsDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property bool stale: false
    property string localError: ""
    readonly property bool editable: !stale && !projects.audioIoBusy && Boolean(report.ready)
    signal saved()
    signal locateRequested(var snapshot, double frame)
    title: qsTr("标记、注释与待办")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(880, parent.width - 32); height: Math.min(660, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showAnnotations(value) { baseline = value; stale = false; localError = ""; filter.currentIndex = 0; load(); open() }
    function load() { report = projects.editSequenceAnnotations(baseline); localError = report.error || "" }
    function refresh() {
        baseline = projects.editSequenceSnapshot((baseline.sequence || {}).versionId || "")
        stale = false; load()
    }
    function kindName(kind) { return kind === "todo" ? qsTr("待办") : kind === "note" ? qsTr("注释") : qsTr("标记") }
    onClosed: { editor.close(); removal.close() }
    SequenceAnnotationDialog { id: editor; projects: dialog.projects; onSaved: { dialog.refresh(); dialog.saved() } }
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) dialog.stale = true }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close()
        }
    }
    contentItem: ColumnLayout {
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: qsTr("版本：%1 · 按时间排序。复制版本后独立保存；定位只打开对应时间的预览，不修改片段。")
                .arg((dialog.baseline.sequence || {}).name || "") }
        RowLayout {
            Layout.fillWidth: true
            Button { objectName: "addSequenceAnnotation"; text: qsTr("添加…"); enabled: dialog.editable; onClicked: editor.showAnnotation(dialog.baseline, {}) }
            Button { objectName: "refreshSequenceAnnotations"; text: qsTr("重新读取"); enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
            ComboBox { id: filter; objectName: "sequenceAnnotationFilter"; Layout.fillWidth: true
                model: [qsTr("全部"), qsTr("未完成待办"), qsTr("已完成待办")]; Accessible.name: qsTr("标记筛选") }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#FFB4A9"
            text: dialog.stale ? qsTr("作品已变化，请重新读取后操作。") : dialog.localError }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("列表获得焦点后可用 ↑／↓ 选择，Enter 编辑。") }
        ListView {
            id: entries; objectName: "sequenceAnnotationsList"; Layout.fillWidth: true; Layout.fillHeight: true
            clip: true; spacing: 8; reuseItems: true; activeFocusOnTab: true
            Accessible.name: qsTr("版本标记列表") + (currentItem ? " · " + currentItem.modelData.title : "")
            Keys.onReturnPressed: { if (dialog.editable && currentIndex >= 0 && currentIndex < count) editor.showAnnotation(dialog.baseline, model[currentIndex]) }
            model: (dialog.report.items || []).filter(function(item) {
                return filter.currentIndex === 0 || item.kind === "todo" && item.completed === (filter.currentIndex === 2)
            })
            ScrollBar.vertical: ScrollBar {}
            Label { anchors.centerIn: parent; visible: entries.count === 0; text: qsTr("此筛选下没有标记") }
            delegate: Frame {
                id: row; required property var modelData; required property int index
                width: entries.width; height: contents.implicitHeight + 24
                background: Rectangle { color: "#212327"; border.color: entries.currentIndex === row.index ? "#C49A57" : "#3A3D42"; radius: 4 }
                ColumnLayout {
                    id: contents; anchors.fill: parent; spacing: 6
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: dialog.kindName(row.modelData.kind) + (row.modelData.kind === "todo" ? (row.modelData.completed ? qsTr(" · 已完成") : qsTr(" · 未完成")) : "")
                            + " · " + row.modelData.title }
                    Label { Layout.fillWidth: true; textFormat: Text.PlainText; elide: Text.ElideRight; text: row.modelData.body; visible: text.length > 0 }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("第 %1 帧 · %2 NDF").arg(row.modelData.frame).arg(row.modelData.timecode) }
                    Flow {
                        Layout.fillWidth: true; spacing: 8
                        Button { objectName: "editAnnotation_" + row.modelData.id; text: qsTr("编辑…"); enabled: dialog.editable
                            Accessible.name: qsTr("编辑标记：%1").arg(row.modelData.title)
                            onClicked: editor.showAnnotation(dialog.baseline, row.modelData) }
                        Button { objectName: "locateAnnotation_" + row.modelData.id; text: qsTr("定位预览…"); enabled: dialog.editable
                            Accessible.name: qsTr("定位标记：%1").arg(row.modelData.title)
                            onClicked: { dialog.close(); dialog.locateRequested(dialog.baseline, row.modelData.frame) } }
                        Button { objectName: "removeAnnotation_" + row.modelData.id; text: qsTr("删除…"); enabled: dialog.editable
                            Accessible.name: qsTr("删除标记：%1").arg(row.modelData.title)
                            onClicked: { removal.item = row.modelData; removal.open() } }
                    }
                }
            }
        }
    }
    footer: DialogButtonBox { Button { text: qsTr("关闭"); onClicked: dialog.close() } }
    Dialog {
        id: removal; objectName: "removeSequenceAnnotationDialog"; property var item: ({})
        modal: true; parent: Overlay.overlay; anchors.centerIn: parent; title: qsTr("删除标记")
        width: Math.min(440, parent.width - 32); height: Math.min(260, parent.height - 32); palette: dialog.palette
        background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
        contentItem: Label { text: qsTr("删除“%1”？可从当前版本的剪辑历史撤销。").arg(removal.item.title || ""); wrapMode: Text.Wrap; textFormat: Text.PlainText }
        footer: DialogButtonBox {
            Button { text: qsTr("取消"); onClicked: removal.close() }
            Button { objectName: "confirmRemoveSequenceAnnotation"; text: qsTr("删除"); enabled: dialog.editable
                onClicked: {
                    if (dialog.projects.removeEditSequenceAnnotation(dialog.baseline, removal.item.id, true)) { removal.close(); dialog.refresh(); dialog.saved() }
                    else { removal.close(); dialog.localError = dialog.projects.errorMessage }
                } }
        }
    }
}
