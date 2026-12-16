import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "privacyRecordsDialog"
    required property var projects
    property var records: []
    property var selectedIds: []
    property var selectedRecord: ({})
    property var cleanupPreview: ({})
    property string localError: ""
    property string projectId: ""
    title: qsTr("外部服务发送记录")
    modal: true; focus: true; closePolicy: Popup.CloseOnEscape
    parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(880, parent.width - 32); height: Math.min(800, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { textFormat: Text.PlainText; text: dialog.title; padding: 12; font.pixelSize: 18; color: "#ECEDEF" }
    function refresh() {
        records = projects.externalSendRecords; selectedIds = []; selectedRecord = ({}); cleanupPreview = ({}); localError = ""; confirmed.checked = false
    }
    function showManager() { projectId = projects.currentProjectId; refresh(); open() }
    function choose(id, checked) {
        var ids = selectedIds.filter(item => item !== id)
        if (checked) ids.push(id)
        selectedIds = ids; cleanupPreview = ({}); confirmed.checked = false
    }
    function operationName(value) {
        return ({story_development: qsTr("故事构思"), bible_suggest: qsTr("设定建议"), bible_update_suggest: qsTr("设定修改建议"),
            script_generate: qsTr("生成剧本"), script_continue: qsTr("续写"), script_rewrite: qsTr("改写"), script_compress: qsTr("压缩"),
            script_expand: qsTr("扩写"), script_polish: qsTr("润色"), script_style_adjust: qsTr("风格调整"),
            script_analysis: qsTr("内容分析"), storyboard_generate: qsTr("分镜生成"), image_generate: qsTr("图片生成"), video_generate: qsTr("视频生成")})[value] || value
    }
    Connections {
        target: dialog.projects
        function onProjectChanged() { if (dialog.visible && dialog.projectId !== dialog.projects.currentProjectId) dialog.close() }
        function onAiGenerationTasksChanged() {
            if (!dialog.visible) return
            dialog.cleanupPreview = ({}); confirmed.checked = false
        }
    }
    Connections {
        target: dialog.contentItem.Window.window
        function onActiveFocusItemChanged() { if (dialog.visible) FocusNavigation.reveal(dialog.contentItem.Window.window.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        spacing: 8
        Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
            text: qsTr("记录默认随作品保留。撤销服务授权只阻止后续发送；清理本地记录或删除作品不会自动删除服务端副本。") }
        Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#F2B8B5"; text: dialog.localError; visible: text.length > 0; Accessible.name: text }
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 8
                Label { textFormat: Text.PlainText; text: qsTr("本作品共 %1 条外部服务任务记录").arg(dialog.records.length); color: "#ECEDEF" }
                Repeater {
                    model: dialog.records
                    RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        CheckBox { objectName: "privacySelect_" + parent.modelData.id; text: qsTr("选择清理"); Accessible.name: qsTr("选择清理 %1").arg(parent.modelData.service)
                            checked: dialog.selectedIds.indexOf(parent.modelData.id) >= 0
                            onToggled: dialog.choose(parent.modelData.id, checked) }
                        Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#ECEDEF"; text: parent.modelData.service + " · " + dialog.operationName(parent.modelData.purpose) + "\n" + (parent.modelData.attemptedAt || parent.modelData.createdAt) }
                        Button { text: qsTr("查看范围"); objectName: "privacyInspect_" + parent.modelData.id; onClicked: dialog.selectedRecord = parent.modelData }
                    }
                }
                Label { textFormat: Text.PlainText; visible: !!dialog.selectedRecord.id; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: "#ECEDEF"
                    text: qsTr("服务：%1\n地址：%2\n用途：%3\n%4").arg(dialog.selectedRecord.service || "").arg(dialog.selectedRecord.endpoint || "").arg(dialog.operationName(dialog.selectedRecord.purpose || "")).arg(dialog.selectedRecord.timeNotice || "") }
                Repeater {
                    model: dialog.selectedRecord.sources || []
                    Label { textFormat: Text.PlainText; required property var modelData; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: "#A5A8AE"
                        text: qsTr("范围：%1 · %2").arg(modelData.title || modelData.name || modelData.type || qsTr("已选内容")).arg(modelData.id || "") }
                }
                Label { textFormat: Text.PlainText; visible: !!dialog.selectedRecord.id; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: "#A5A8AE"
                    text: qsTr("参考资产：%1").arg((dialog.selectedRecord.referenceAssetIds || []).join("、") || qsTr("未记录独立参考资产")) }
                Label { textFormat: Text.PlainText; visible: !!dialog.selectedRecord.id; text: qsTr("发送请求正文"); color: "#ECEDEF" }
                TextArea { objectName: "privacyRequestText"; visible: !!dialog.selectedRecord.id; Layout.fillWidth: true; Layout.preferredHeight: 140
                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; text: dialog.selectedRecord.requestText || ""; Accessible.name: qsTr("发送请求正文，只读")
                    Keys.priority: Keys.BeforeItem
                    Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                    Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true } }
                Label { textFormat: Text.PlainText; visible: !!dialog.selectedRecord.id; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: "#A5A8AE"
                    text: qsTr("发送指令：%1\n服务资料：%2").arg(dialog.selectedRecord.systemInstruction || qsTr("无")).arg(dialog.selectedRecord.dataHandling || qsTr("未知")) }
                Button { objectName: "privacyPreviewCleanup"; text: qsTr("核对所选清理范围"); enabled: dialog.selectedIds.length > 0
                    onClicked: { dialog.cleanupPreview = dialog.projects.previewSendRecordCleanup(dialog.selectedIds); confirmed.checked = false; dialog.localError = dialog.cleanupPreview.ready ? "" : dialog.cleanupPreview.error } }
                Label { textFormat: Text.PlainText; visible: !!dialog.cleanupPreview.ready; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E9C477"; text: dialog.cleanupPreview.notice || "" }
                Repeater {
                    model: dialog.cleanupPreview.records || []
                    Label { textFormat: Text.PlainText; required property var modelData; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: "#ECEDEF"
                        text: qsTr("将清理：%1 · %2 · %3（候选内容 %4 字符）").arg(modelData.service).arg(dialog.operationName(modelData.purpose)).arg(modelData.createdAt).arg(modelData.candidateCharacters) }
                }
                CheckBox { id: confirmed; objectName: "privacyCleanupConsent"; visible: !!dialog.cleanupPreview.ready
                    text: qsTr("确认清理上述本地记录及其任务候选，了解服务端副本不会因此删除")
                    Layout.fillWidth: true; contentItem: Label { textFormat: Text.PlainText; text: confirmed.text; wrapMode: Text.Wrap; leftPadding: confirmed.indicator.width + confirmed.spacing; color: "#ECEDEF" } }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Button { objectName: "privacyRefresh"; text: qsTr("刷新记录"); onClicked: dialog.refresh() }
            Button { objectName: "privacyClearRecords"; text: qsTr("清理已确认的本地记录"); enabled: !!dialog.cleanupPreview.ready && confirmed.checked
                onClicked: { if (dialog.projects.clearSendRecords(dialog.cleanupPreview, confirmed.checked)) dialog.refresh(); else dialog.localError = dialog.projects.errorMessage } }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
}
