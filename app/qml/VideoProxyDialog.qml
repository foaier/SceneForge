import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "videoProxyDialog"
    required property var projects
    required property var proxies
    property var baseline: ({})
    property var availableAssets: []
    property var availableStreams: []
    property string selectedAsset: ""
    property int selectedStream: -1
    property bool stale: false
    readonly property bool reviewed: proxies.status === "review" && !stale && proxies.report.assetId === selectedAsset
    readonly property bool cleanupReviewed: proxies.status === "cleanup_review" && !stale
    title: qsTr("视频代理")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(800, parent.width - 32); height: Math.min(840, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showProxies(state) {
        if (proxies.busy) return
        proxies.reset(); baseline = state; stale = false; availableStreams = []; selectedStream = -1
        availableAssets = proxies.assets(state); selectedAsset = availableAssets.length ? availableAssets[0].id : ""
        dimension.currentIndex = 1; consent.checked = false; cleanupConsent.checked = false; open()
    }
    function clearReview() { consent.checked = false; cleanupConsent.checked = false; proxies.reset() }
    onClosed: { reconnectFile.close(); proxies.reset() }
    Connections {
        target: dialog.proxies
        function onChanged() {
            if (!dialog.visible) return
            if (dialog.proxies.status === "review") {
                dialog.availableStreams = dialog.proxies.streams.filter(function(s) { return s.type === "video" && s.canInspect })
                dialog.selectedStream = dialog.proxies.report.streamIndex
            }
            consent.checked = false
            cleanupConsent.checked = false
        }
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; consent.checked = false; cleanupConsent.checked = false } }
        function onProjectChanged() { if (dialog.visible) { dialog.stale = true; consent.checked = false; cleanupConsent.checked = false } }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    FileDialog {
        id: reconnectFile; title: qsTr("选择与登记内容一致的代理副本")
        fileMode: FileDialog.OpenFile; nameFilters: [qsTr("视频代理 (*.mkv)")]
        onAccepted: { if (dialog.reviewed && consent.checked) dialog.proxies.reconnect(selectedFile, true) }
    }
    contentItem: ScrollView {
        id: scroll; contentWidth: availableWidth; clip: true
        ColumnLayout {
            width: scroll.availableWidth; spacing: 12
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("为选定视频流生成较小的副本，保留帧数、帧率、位深、色彩和显示比例。先检查方案，再确认生成。声音与字幕继续引用原件。") }
            Label { visible: dialog.availableAssets.length === 0; Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("尚无视频素材，请先在分镜中导入视频。") }
            ComboBox {
                id: assets; objectName: "videoProxyAsset"; Layout.fillWidth: true
                model: dialog.availableAssets; textRole: "label"; Accessible.name: qsTr("代理来源视频")
                currentIndex: dialog.availableAssets.findIndex(function(a) { return a.id === dialog.selectedAsset })
                enabled: !dialog.proxies.busy && !dialog.stale
                onActivated: function(index) {
                    dialog.clearReview(); dialog.selectedAsset = model[index].id; dialog.availableStreams = []; dialog.selectedStream = -1
                }
            }
            ComboBox {
                objectName: "videoProxyStream"; Layout.fillWidth: true; model: dialog.availableStreams; textRole: "label"
                Accessible.name: qsTr("代理视频流")
                currentIndex: dialog.availableStreams.findIndex(function(s) { return s.index === dialog.selectedStream })
                displayText: count === 0 ? qsTr("首次检查自动选择第一条可用视频流") : currentText
                enabled: count > 0 && !dialog.proxies.busy && !dialog.stale
                onActivated: function(index) { dialog.clearReview(); dialog.selectedStream = model[index].index }
            }
            ComboBox {
                id: dimension; objectName: "videoProxyDimension"; Layout.fillWidth: true
                model: [320, 640, 1280, 1920]; Accessible.name: qsTr("代理长边像素上限")
                displayText: qsTr("长边最多 %1 像素").arg(currentText)
                enabled: !dialog.proxies.busy && !dialog.stale
                onActivated: dialog.clearReview()
            }
            Button { objectName: "inspectVideoProxy"; text: qsTr("检查原件与代理方案"); Accessible.name: text
                enabled: dialog.selectedAsset.length > 0 && !dialog.projects.audioIoBusy && !dialog.stale
                onClicked: dialog.proxies.inspect(dialog.baseline, dialog.selectedAsset, dialog.selectedStream, dimension.model[dimension.currentIndex]) }
            Label { objectName: "videoProxyMessage"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.stale ? qsTr("作品已变化，请关闭窗口并重新读取。") : dialog.proxies.message
                color: dialog.stale || dialog.proxies.status === "failed" ? "#E6BD74" : "#ECEDEF" }
            ColumnLayout {
                Layout.fillWidth: true; visible: dialog.reviewed; spacing: 12
                Label { objectName: "videoProxyState"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    color: dialog.proxies.report.state === "ready" ? "#AECFAF" : "#E6BD74"; text: dialog.proxies.report.detail || "" }
                Label { objectName: "videoProxySummary"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: dialog.proxies.report.summary || "" }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    visible: Boolean(dialog.proxies.report.hasProxy); text: dialog.proxies.report.currentProxy || "" }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#B7BBC2"
                    text: dialog.proxies.report.storage || "" }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E6BD74"
                    text: qsTr("生成后可在音画预览中选择使用视频代理，或切回原件查看同一区间。最终成片输出仍在开发。") }
                CheckBox { id: consent; objectName: "confirmVideoProxyPlan"; Layout.fillWidth: true
                    text: qsTr("已核对上述方案，确认生成或重连代理"); Accessible.name: text
                    enabled: dialog.reviewed && !dialog.proxies.busy
                    contentItem: Label { text: consent.text; wrapMode: Text.Wrap; leftPadding: consent.indicator.width + consent.spacing
                        verticalAlignment: Text.AlignVCenter; color: "#ECEDEF" } }
                Flow {
                    Layout.fillWidth: true; spacing: 8
                    Button { objectName: "generateVideoProxy"; text: qsTr("生成代理"); Accessible.name: text
                        enabled: dialog.reviewed && consent.checked && !dialog.projects.audioIoBusy
                        onClicked: dialog.proxies.generate(true) }
                    Button { objectName: "reconnectVideoProxy"; text: qsTr("选择副本重连…"); Accessible.name: text
                        enabled: dialog.reviewed && consent.checked && Boolean(dialog.proxies.report.canReconnect) && !dialog.projects.audioIoBusy
                        onClicked: reconnectFile.open() }
                }
            }
            Rectangle { Layout.fillWidth: true; height: 1; color: "#3A3D42" }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("整理旧代理：检查本作品中已被新代理替代的副本与可释放空间。只清理归属和内容可核验的旧文件，保留原件、当前代理及不明文件。") }
            Button { objectName: "inspectVideoProxyCleanup"; text: qsTr("检查旧代理与可释放空间"); Accessible.name: text
                enabled: !dialog.projects.audioIoBusy && !dialog.stale
                onClicked: dialog.proxies.inspectCleanup(dialog.baseline) }
            CheckBox { id: cleanupConsent; objectName: "confirmVideoProxyCleanup"; Layout.fillWidth: true
                visible: dialog.cleanupReviewed; enabled: dialog.cleanupReviewed && dialog.proxies.report.entries > 0 && !dialog.proxies.busy
                text: qsTr("确认清理上方列出的旧代理范围；取消会保留已经完成的清理"); Accessible.name: text
                contentItem: Label { text: cleanupConsent.text; wrapMode: Text.Wrap; leftPadding: cleanupConsent.indicator.width + cleanupConsent.spacing
                    verticalAlignment: Text.AlignVCenter; color: "#ECEDEF" } }
            Button { objectName: "cleanVideoProxies"; text: qsTr("清理已核验的旧代理"); Accessible.name: text
                visible: dialog.cleanupReviewed
                enabled: dialog.cleanupReviewed && cleanupConsent.checked && dialog.proxies.report.entries > 0 && !dialog.projects.audioIoBusy
                onClicked: dialog.proxies.clean(true) }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "cancelVideoProxy"; text: qsTr("取消任务"); Accessible.name: text; visible: dialog.proxies.busy; onClicked: dialog.proxies.cancel() }
        Button { objectName: "closeVideoProxy"; text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
