import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceOriginsDialog"
    required property var projects
    property var baseline: ({})
    property string contentId: ""
    property var report: ({})
    property bool stale: false
    property string localError: ""
    readonly property var selected: choices.currentIndex >= 0 ? (report.entries || [])[choices.currentIndex] || ({}) : ({})
    signal navigateRequested(var target)
    title: qsTr("剪辑来源与关联")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(900, parent.width - 32); height: Math.min(760, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function kindName(kind) {
        var names = {asset:qsTr("素材登记"), shot:qsTr("镜头"), scene:qsTr("场次"), script:qsTr("剧本段落"),
            bible:qsTr("创作设定"), dialogue:qsTr("表演台词"), dialogueCandidate:qsTr("对白录音候选"),
            sound:qsTr("背景声音"), soundCandidate:qsTr("背景声音候选"), subtitle:qsTr("字幕轨"), visual:qsTr("视觉参考图片"), graphic:qsTr("图形内容")}
        return names[kind] || kind
    }
    function showOrigins(value, id) { baseline = value; contentId = id; stale = false; localError = ""; load(""); open() }
    function load(key) {
        report = projects.editSequenceOrigins(baseline, contentId)
        choices.model = (report.entries || []).map(function(item) {
            return {key:item.key, label:kindName(item.kind) + " · " + item.title + (!item.available ? qsTr(" [来源缺失]") : item.warning ? qsTr(" [需核对]") : "")}
        })
        choices.currentIndex = choices.count ? Math.max(0, choices.model.findIndex(function(item) { return item.key === key })) : -1
        localError = report.error || ""
    }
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
            text: qsTr("%1 · %2\n仅按已保存的关联身份查找。查看或跳转不改写剪辑，来源当前内容可能已变化。")
                .arg((dialog.baseline.sequence || {}).name || "").arg(dialog.report.label || "") }
        ComboBox { id: choices; objectName: "sequenceOriginChoice"; Layout.fillWidth: true; textRole: "label"
            Accessible.name: qsTr("片段关联来源"); enabled: !dialog.stale; onActivated: details.cursorPosition = 0 }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: dialog.selected.id ? qsTr("来源身份：%1").arg(dialog.selected.id)
                + (dialog.selected.versionId ? qsTr("\n剧本版本身份：%1").arg(dialog.selected.versionId) : "") : qsTr("没有可定位的来源") }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"; text: dialog.selected.warning || "" }
        ScrollView {
            Layout.fillWidth: true; Layout.fillHeight: true; clip: true
            TextArea { id: details; objectName: "sequenceOriginDetails"; readOnly: true; selectByMouse: true
                text: dialog.selected.text || ""; textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap
                Accessible.name: qsTr("来源内容与登记详情")
                Keys.priority: Keys.BeforeItem
                Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true } }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#FFB4A9"
            text: dialog.stale ? qsTr("作品已变化，请重新读取后查看或打开来源。当前显示的是打开窗口时的记录。") : dialog.localError }
    }
    footer: DialogButtonBox {
        Button { objectName: "refreshSequenceOrigins"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy
            onClicked: {
                var key = dialog.selected.key || ""
                dialog.baseline = dialog.projects.editSequenceSnapshot((dialog.baseline.sequence || {}).versionId || "")
                dialog.stale = false; dialog.load(key)
            } }
        Button { objectName: "openSequenceOrigin"; text: qsTr("打开来源"); Accessible.name: text; enabled: !dialog.stale && Boolean(dialog.selected.available)
                && dialog.selected.kind !== "asset" && !dialog.projects.audioIoBusy
            onClicked: {
                var target = dialog.projects.resolveEditSequenceOrigin(dialog.baseline, dialog.contentId, dialog.selected.key)
                if (!target.ready) { dialog.localError = target.error; return }
                dialog.navigateRequested(target)
            } }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
