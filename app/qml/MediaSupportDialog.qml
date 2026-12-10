import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "mediaSupportDialog"
    required property var projects
    required property var capabilities
    required property var extraction
    property var processor
    property var baseline: ({})
    property var availableAssets: []
    property string selectedAsset: ""
    property int selectedStream: -1
    property bool stale: false
    readonly property bool currentReport: capabilities.report.assetId === selectedAsset
        && capabilities.report.selectedStream === selectedStream && selectedStream >= 0 && !capabilities.busy
    title: qsTr("媒体属性与支持范围")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(850, parent.width - 32); height: Math.min(850, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showSupport(state, assetId) {
        if (capabilities.busy) return
        capabilities.reset(); baseline = state; stale = false; selectedStream = -1
        availableAssets = capabilities.assets(state)
        selectedAsset = availableAssets.some(function(a) { return a.id === assetId }) ? assetId
            : availableAssets.length ? availableAssets[0].id : ""
        pages.currentIndex = 0; open()
    }
    onClosed: { capabilities.reset(); extraction.reset() }
    Connections {
        target: dialog.extraction
        function onChanged() {
            if (!dialog.extraction.busy && dialog.extraction.status === "completed") {
                dialog.capabilities.reset()
                dialog.selectedStream = -1
                dialog.capabilities.inspect(dialog.baseline, dialog.selectedAsset, -1)
            }
        }
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) dialog.stale = true }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() { if (dialog.visible) dialog.stale = true }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        TabBar {
            id: pages; objectName: "mediaSupportPages"; Layout.fillWidth: true
            TabButton { text: qsTr("检查素材"); Accessible.name: text }
            TabButton { text: qsTr("当前产品支持范围"); Accessible.name: text }
        }
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                ColumnLayout {
                    visible: pages.currentIndex === 0; Layout.fillWidth: true; spacing: 10
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("先查看容器中的流，再核验选定视频或声音流。清单中的申报信息不等于实际解码结果。图片属性可在版本规格中核验。") }
                    ComboBox {
                        id: assetChoice; objectName: "mediaSupportAsset"; Layout.fillWidth: true
                        model: dialog.availableAssets; textRole: "label"; Accessible.name: qsTr("待检查媒体素材")
                        currentIndex: dialog.availableAssets.findIndex(function(a) { return a.id === dialog.selectedAsset })
                        enabled: !dialog.capabilities.busy && !dialog.stale
                        onActivated: function(index) { dialog.capabilities.reset(); dialog.selectedAsset = model[index].id; dialog.selectedStream = -1 }
                    }
                    Button { objectName: "inspectMediaStreams"; text: qsTr("查看媒体流清单"); Accessible.name: text
                        enabled: dialog.selectedAsset.length > 0 && !dialog.projects.audioIoBusy && !dialog.stale
                        onClicked: { dialog.selectedStream = -1; dialog.capabilities.inspect(dialog.baseline, dialog.selectedAsset, -1) } }
                    Label { visible: dialog.availableAssets.length === 0; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("尚无登记的视频或声音素材；可先在分镜中导入。支持范围无需素材即可查看。") }
                    ComboBox {
                        id: streamChoice; objectName: "mediaSupportStream"; Layout.fillWidth: true
                        model: dialog.capabilities.streams; textRole: "label"; Accessible.name: qsTr("待核验媒体流")
                        currentIndex: (dialog.capabilities.streams || []).findIndex(function(s) { return s.index === dialog.selectedStream })
                        enabled: count > 0 && !dialog.capabilities.busy && !dialog.stale
                        onActivated: function(index) { dialog.selectedStream = model[index].index }
                    }
                    Label { objectName: "mediaStreamDescription"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: streamChoice.currentIndex >= 0 ? streamChoice.model[streamChoice.currentIndex].description + "\n" + streamChoice.model[streamChoice.currentIndex].statusLabel : qsTr("选择一条媒体流以查看申报信息。") }
                    Button { objectName: "inspectMediaActual"; text: qsTr("核验选定流的实际属性"); Accessible.name: text
                        enabled: streamChoice.currentIndex >= 0 && Boolean(streamChoice.model[streamChoice.currentIndex].canInspect)
                            && !dialog.projects.audioIoBusy && !dialog.stale
                        onClicked: dialog.capabilities.inspect(dialog.baseline, dialog.selectedAsset, dialog.selectedStream) }
                    Button { objectName: "openMediaProcessing"; visible: Boolean(dialog.processor); Layout.fillWidth: true
                        text: qsTr("打开独立媒体处理…"); Accessible.name: text; onClicked: mediaProcessingDialog.showProcessor() }
                    Label { objectName: "mediaSupportMessage"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        color: dialog.stale ? "#E6BD74" : "#ECEDEF"
                        text: dialog.stale ? qsTr("作品已变化，请关闭并重新打开检查。") : dialog.capabilities.message }
                    ColumnLayout {
                        Layout.fillWidth: true; visible: dialog.currentReport
                        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            text: qsTr("实际核验时间：%1\n当前剪辑：%2").arg(dialog.capabilities.checkedAt).arg(dialog.capabilities.report.statusLabel || "") }
                        Repeater {
                            model: dialog.currentReport ? (dialog.capabilities.report.facts || []) : []
                            delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                text: modelData.label + "：" + modelData.value; color: modelData.known ? "#ECEDEF" : "#E6BD74" }
                        }
                        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("已核验的独立媒体操作：视频可按完整解码顺序指定帧号提取 PNG（不应用方向矩阵或序列效果）；声音可提取为完整浮点 WAV，保留原采样率、声道和实际解码样本（可能包含编码填充）。每个来源最多 2 GiB；输出分别最多 512 MiB／1 GiB。输出附有同名来源及登记授权摘要 JSON；写入新文件，不覆盖原件或已有结果。") }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: dialog.currentReport && !dialog.capabilities.busy && dialog.selectedStream >= 0
                            SpinBox { id: frameNumber; objectName: "mediaExtractFrame"; from: 0; to: 20736000; editable: true; enabled: dialog.capabilities.report.mediaType === "video"; Accessible.name: qsTr("提取视频帧号") }
                            Button { objectName: "extractMediaFrame"; text: qsTr("提取当前视频帧 PNG…"); enabled: frameNumber.enabled && !dialog.extraction.busy
                                onClicked: frameSave.open() }
                            Button { objectName: "extractMediaAudio"; text: qsTr("提取完整声音 WAV…"); enabled: dialog.capabilities.report.mediaType === "audio" && !dialog.extraction.busy
                                onClicked: audioSave.open() }
                        }
                        Label { Layout.fillWidth: true; visible: dialog.extraction.message.length > 0; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.extraction.message; color: dialog.extraction.status === "failed" ? "#FFB4A9" : "#ECEDEF" }
                        Repeater {
                            model: dialog.currentReport ? (dialog.capabilities.report.operations || []) : []
                            delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                text: modelData.label + " · " + modelData.statusLabel + "\n" + modelData.description }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true; visible: pages.currentIndex === 1; spacing: 14
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("支持状态按具体操作区分。处理上限不等于实时性能保证；可导入不代表完整编辑或无损交付。有限支持需查看具体限制并确认，待确认与不支持的处理不会执行。") }
                    Repeater {
                        model: dialog.capabilities.matrix
                        delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            text: modelData.scope + " · " + modelData.statusLabel + "\n" + modelData.description }
                    }
                }
            }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "cancelMediaExtraction"; visible: dialog.extraction.busy; text: qsTr("取消提取"); onClicked: dialog.extraction.cancel() }
        Button { objectName: "cancelMediaInspection"; visible: dialog.capabilities.busy; text: qsTr("取消检查"); Accessible.name: text; onClicked: dialog.capabilities.cancel() }
        Button { objectName: "closeMediaSupport"; text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
    FileDialog { id: frameSave; title: qsTr("保存独立 PNG 画面"); fileMode: FileDialog.SaveFile; nameFilters: [qsTr("PNG 图像 (*.png)")]
        onAccepted: dialog.extraction.extractFrame(dialog.baseline, dialog.selectedAsset, dialog.selectedStream, frameNumber.value, selectedFile) }
    FileDialog { id: audioSave; title: qsTr("保存独立 WAV 声音"); fileMode: FileDialog.SaveFile; nameFilters: [qsTr("WAV 声音 (*.wav)")]
        onAccepted: dialog.extraction.extractAudio(dialog.baseline, dialog.selectedAsset, dialog.selectedStream, selectedFile) }
    MediaProcessingDialog { id: mediaProcessingDialog; processor: dialog.processor }
}
