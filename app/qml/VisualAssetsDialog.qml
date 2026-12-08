import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

Dialog {
    id: root
    required property var controller
    required property var imageGenerationController
    required property var settingsController
    property var baseline: ({})
    property string referenceId: ""
    property string selectedId: ""
    property string compareId: ""
    property bool recovering: false
    property var selected: ({})
    property url selectedImageUrl: ""
    signal requestSettings()
    property var imageTasks: controller.aiGenerationTasks.filter(function(task) {
        return task.operation === "image_generate" && task.targetId === root.referenceId
    })
    objectName: "visualAssetsDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(760, parent.width - 32)
    height: Math.min(560, parent.height - 32)
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("参考图片与来源")
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    palette.placeholderText: "#9EA2AA"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function ensureVisible(item) {
        if (!item.activeFocus) return
        Qt.callLater(function() {
            let view = scroll.contentItem
            let point = item.mapToItem(view.contentItem, 0, 0)
            view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, point.y - 16))
        })
    }
    function acceptImage(url) {
        let ok = recovering ? controller.recoverVisualImage(baseline, selectedId, url)
            : controller.importVisualImage(baseline, url, {})
        if (ok) {
            if (!recovering) {
                let entries = controller.visualReferenceSnapshot(referenceId).reference.assets
                selectedId = entries[entries.length - 1].id
            }
            refresh()
        }
    }
    function refresh() {
        baseline = controller.visualReferenceSnapshot(referenceId)
        selected = ((baseline.reference || {}).assets || []).find(a => a.id === selectedId) || ({})
        source.text = selected.source || ""
        rights.currentIndex = Math.max(0, ["unknown", "owned", "licensed"].indexOf(selected.rightsStatus))
        rightsNote.text = selected.rightsNote || ""
        status.currentIndex = Math.max(0, ["candidate", "accepted", "rejected", "archived"].indexOf(selected.status))
        selectedImageUrl = selectedId ? controller.visualImageUrl(referenceId, selectedId) : ""
        if (compareId === selectedId || !((baseline.reference || {}).assets || []).some(a => a.id === compareId))
            compareId = ""
    }
    function showReference(id) {
        referenceId = id; selectedId = ""; refresh(); controller.clearError(); open()
    }
    function showImageOrigin(id, assetId) {
        var snapshot = controller.visualReferenceSnapshot(id)
        if (!snapshot.reference || !(snapshot.reference.assets || []).some(function(item) { return item.id === assetId })) return false
        referenceId = id; selectedId = assetId; refresh(); controller.clearError(); open(); return true
    }
    function imageTaskStatus(status) {
        return ({awaiting_confirmation: qsTr("待确认"), running: qsTr("生成中"), succeeded: qsTr("已返回候选"),
                 failed: qsTr("失败"), cancelled: qsTr("已取消"), interrupted: qsTr("已中断")})[status] || status
    }
    contentItem: ColumnLayout {
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.controller.storyImpacts.some(item => item.visualReferenceId === root.referenceId && item.reviewStatus === "open")
                ? qsTr("该参考的上游内容有变化，图片可能过期。请在影响追踪中查看依据后，调整参考或明确保留当前图片。") : ""
            wrapMode: Text.Wrap
            color: "#E7BE7A"
        }
        RowLayout {
            Layout.fillWidth: true
            Button { objectName: "importVisualImage"; text: qsTr("添加图片…"); onClicked: { root.recovering = false; fileDialog.open() } }
            Button { objectName: "generateVisualImage"; text: qsTr("AI 生成候选…"); enabled: !!root.referenceId; onClicked: imageGenerationDialog.openForReference(root.referenceId) }
            Button { text: qsTr("刷新记录"); onClicked: root.refresh() }
            Label { Layout.fillWidth: true; text: qsTr("PNG/JPEG，≤32 MiB、1600 万像素。新增为候选，授权默认为待确认。"); wrapMode: Text.Wrap }
        }
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.imageTasks.length > 0
            Label { text: qsTr("本参考的图片生成任务") }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(78, root.imageTasks.length * 34)
                clip: true
                ColumnLayout {
                    width: parent.width
                    Repeater {
                        model: root.imageTasks
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: root.imageTaskStatus(modelData.status) + " · " + modelData.serviceName + " / " + modelData.model
                                      + (modelData.usage && Object.keys(modelData.usage).length > 0
                                         ? " · " + qsTr("用量") + " " + JSON.stringify(modelData.usage).slice(0, 120) : "")
                                      + (modelData.errorMessage ? " · " + modelData.errorMessage : "")
                                wrapMode: Text.Wrap
                            }
                            Button {
                                visible: ["failed", "cancelled", "interrupted"].indexOf(modelData.status) >= 0
                                text: qsTr("重试")
                                onClicked: {
                                    const retryId = root.imageGenerationController.prepareRetry(modelData.id)
                                    if (retryId) imageGenerationDialog.openTaskPreview(retryId)
                                }
                            }
                            Button {
                                visible: ["awaiting_confirmation", "running"].indexOf(modelData.status) >= 0
                                text: qsTr("取消")
                                onClicked: root.imageGenerationController.cancelTask(modelData.id)
                            }
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                Layout.preferredWidth: 150
                Layout.fillHeight: true
                clip: true
                model: (root.baseline.reference || {}).assets || []
                delegate: ItemDelegate {
                    id: imageRow
                    required property var modelData
                    width: ListView.view.width
                    objectName: "visualAsset_" + modelData.id
                    text: modelData.source + "\n" + ({candidate: qsTr("候选"), accepted: qsTr("已采用"), rejected: qsTr("已拒绝"), archived: qsTr("已归档")}[modelData.status] || qsTr("未知状态"))
                    highlighted: modelData.id === root.selectedId
                    palette.buttonText: "#ECEDEF"
                    palette.highlightedText: "#ECEDEF"
                    background: Rectangle {
                        color: imageRow.highlighted ? "#4A4032" : imageRow.hovered ? "#34373C" : "#222428"
                        border.color: imageRow.activeFocus ? "#C49A57" : "#3A3D42"
                        radius: 3
                    }
                    onClicked: { root.selectedId = modelData.id; root.refresh() }
                }
            }
            ScrollView {
                id: scroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: scroll.availableWidth
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 210
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Label { Layout.fillWidth: true; text: root.selectedId ? (root.selected.source || qsTr("来源待填写")) : qsTr("未选择图片"); elide: Text.ElideRight }
                            Image {
                                objectName: "visualAssetPreview"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                source: root.selectedImageUrl
                                fillMode: Image.PreserveAspectFit
                                sourceSize: Qt.size(600, 360)
                                asynchronous: true
                                cache: false
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            visible: !!root.compareId
                            Label {
                                Layout.fillWidth: true
                                text: {
                                    const asset = ((root.baseline.reference || {}).assets || []).find(a => a.id === root.compareId)
                                    return asset ? asset.source : ""
                                }
                                elide: Text.ElideRight
                            }
                            Image {
                                objectName: "visualAssetComparisonPreview"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                source: root.compareId ? root.controller.visualImageUrl(root.referenceId, root.compareId) : ""
                                fillMode: Image.PreserveAspectFit
                                sourceSize: Qt.size(600, 360)
                                asynchronous: true
                                cache: false
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("并排比较") }
                        ComboBox {
                            objectName: "visualAssetCompareSelection"
                            Layout.fillWidth: true
                            model: ((root.baseline.reference || {}).assets || []).filter(a => a.id !== root.selectedId)
                            textRole: "source"
                            valueRole: "id"
                            currentIndex: Math.max(0, model.findIndex(a => a.id === root.compareId))
                            onActivated: root.compareId = currentValue
                        }
                        Button { text: qsTr("关闭比较"); enabled: !!root.compareId; onClicked: root.compareId = "" }
                    }
                    Label { Layout.fillWidth: true; text: root.selectedId && !root.selectedImageUrl.toString() ? qsTr("图片缺失或摘要不一致。可补回同一原件，已有内容不会被覆盖。") : ""; wrapMode: Text.Wrap }
                    Label { text: qsTr("来源/作者") }
                    TextField { id: source; objectName: "visualAssetSource"; Layout.fillWidth: true; enabled: !!root.selectedId; Accessible.name: qsTr("图片来源或作者"); onActiveFocusChanged: root.ensureVisible(this) }
                    Label { Layout.fillWidth: true; visible: !!root.selected.generationTaskId; text: qsTr("生成服务：%1\n提示词：%2").arg(root.selected.service || "").arg(root.selected.prompt || ""); wrapMode: Text.Wrap; color: "#B8BBC1"; textFormat: Text.PlainText }
                    Label { text: qsTr("授权状态") }
                    ComboBox { id: rights; objectName: "visualAssetRights"; model: [qsTr("待确认"), qsTr("自有作品"), qsTr("已获授权")]; enabled: !!root.selectedId; Accessible.name: qsTr("图片授权状态"); onActiveFocusChanged: root.ensureVisible(this) }
                    Label { text: qsTr("授权依据与使用范围") }
                    TextArea {
                        id: rightsNote; objectName: "visualAssetRightsNote"
                        Layout.fillWidth: true; Layout.preferredHeight: 70
                        wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; enabled: !!root.selectedId
                        Accessible.name: qsTr("授权依据与使用范围")
                        KeyNavigation.priority: KeyNavigation.BeforeItem
                        KeyNavigation.tab: status
                        KeyNavigation.backtab: rights
                        onActiveFocusChanged: root.ensureVisible(this)
                    }
                    Label { text: qsTr("选择状态") }
                    ComboBox { id: status; objectName: "visualAssetStatus"; model: [qsTr("候选"), qsTr("已采用"), qsTr("已拒绝"), qsTr("已归档")]; enabled: !!root.selectedId; Accessible.name: qsTr("图片选择状态"); onActiveFocusChanged: root.ensureVisible(this) }
                    RowLayout {
                        Button {
                            objectName: "saveVisualAsset"
                            text: qsTr("保存来源与选择")
                            enabled: !!root.selectedId
                            onActiveFocusChanged: root.ensureVisible(this)
                            onClicked: if (root.controller.updateVisualImage(root.baseline, root.selectedId, {source: source.text, rightsStatus: ["unknown", "owned", "licensed"][rights.currentIndex], rightsNote: rightsNote.text, status: ["candidate", "accepted", "rejected", "archived"][status.currentIndex]})) root.refresh()
                        }
                        Button {
                            objectName: "adoptVisualAsset"
                            text: qsTr("采用此图并保留旧图")
                            enabled: !!root.selectedId && root.selected.status !== "accepted"
                                     && root.selected.status !== "rejected" && root.selected.status !== "archived"
                            onClicked: if (root.controller.adoptVisualImage(root.baseline, root.selectedId)) root.refresh()
                        }
                        Button { text: qsTr("补回原图…"); enabled: !!root.selectedId; onClicked: { root.recovering = true; fileDialog.open() } }
                    }
                    Button { objectName: "removeVisualAsset"; text: qsTr("移除本参考中的图片记录…"); enabled: !!root.selectedId; onClicked: removeDialog.open(); onActiveFocusChanged: root.ensureVisible(this) }
                }
            }
        }
        Label { Layout.fillWidth: true; text: root.controller.errorMessage; color: "#E48A82"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
        Button { text: qsTr("关闭"); onClicked: root.close() }
    }
    FileDialog {
        id: fileDialog
        title: root.recovering ? qsTr("补回同一原图") : qsTr("添加参考图片副本")
        nameFilters: [qsTr("图片 (*.png *.jpg *.jpeg)")]
        onAccepted: root.acceptImage(selectedFile)
    }
    Dialog {
        id: removeDialog
        objectName: "removeVisualAssetConfirmation"
        width: Math.min(430, root.width - 32)
        modal: true
        title: qsTr("移除图片记录？")
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Label { text: qsTr("只移除当前参考的记录。其他参考的引用和磁盘原图保留。"); wrapMode: Text.Wrap }
        onAccepted: if (root.controller.removeVisualImage(root.baseline, root.selectedId)) { root.selectedId = ""; root.refresh() }
    }

    ImageGenerationDialog {
        id: imageGenerationDialog
        projectController: root.controller
        generationController: root.imageGenerationController
        settingsController: root.settingsController
        onTaskFinished: function(taskId) {
            const task = root.controller.aiTask(taskId)
            try {
                const result = JSON.parse(task.candidateText || "{}")
                if (result.assetIds && result.assetIds.length > 0) root.selectedId = result.assetIds[result.assetIds.length - 1]
            } catch (error) { }
            root.refresh()
        }
        onRequestSettings: root.requestSettings()
    }
}
