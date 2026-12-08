import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequencePreviewDialog"
    required property var projects
    required property var preview
    property var baseline: ({})
    property var previewPlan: ({})
    property bool stale: false
    property bool initialPictureRevealed: false
    property string localError: ""
    property string multicamGroupId: ""
    property string selectedCameraId: ""
    property string selectionFirst: "0"
    property string selectionEnd: "0"
    readonly property var cameraTiles: ((previewPlan.multicam || {}).tiles || []).filter(function(item) { return item.cameraId.length > 0 })
    signal selectionRequested(string groupId, string cameraId, string firstFrame, string endFrame)
    title: multicamGroupId.length ? qsTr("多机位同步预览") : qsTr("多镜头音画预览")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(960, parent.width - 32); height: Math.min(850, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showPreview(value, startFrame, groupId, endFrame) {
        if (preview.busy) return
        preview.reset(); baseline = value; stale = false; localError = ""
        multicamGroupId = groupId || ""; selectedCameraId = ""
        first.text = startFrame === undefined ? "0" : String(startFrame)
        last.text = endFrame === undefined ? "" : String(endFrame)
        extent.currentIndex = 1; videoProxies.checked = false; inspect()
        selectedCameraId = (cameraTiles[0] || {}).cameraId || ""
        selectionFirst = String(previewPlan.firstFrame || 0); selectionEnd = String(previewPlan.endFrame || 0); open()
    }
    function inspect() {
        if (preview.busy) return
        preview.reset()
        if (!first.text.trim().length) { previewPlan = {ready:false, error:qsTr("请填写起始帧，首帧为 0。")}; return }
        previewPlan = preview.plan(baseline, Number(first.text), last.text.trim().length ? Number(last.text) : -1, extent.model[extent.currentIndex], multicamGroupId)
    }
    function start() {
        inspect()
        initialPictureRevealed = false
        if (previewPlan.ready) preview.start(baseline, previewPlan.firstFrame, previewPlan.endFrame, extent.model[extent.currentIndex], reuse.checked, videoProxies.checked, multicamGroupId)
    }
    onClosed: { clearConfirmation.close(); preview.scopes.enabled = false; preview.reset() }
    Dialog {
        id: clearConfirmation; objectName: "clearSequenceCacheConfirmation"
        parent: Overlay.overlay; anchors.centerIn: parent; modal: true; title: qsTr("清理预览缓存")
        width: Math.min(440, parent.width - 32)
        height: Math.min(240, parent.height - 32)
        palette: dialog.palette
        background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
        contentItem: Label { text: qsTr("清理所有作品可识别的本机画面预览缓存。下次预览需要重新准备，作品原件和剪辑不受影响。"); wrapMode: Text.Wrap }
        footer: DialogButtonBox {
            Button { text: qsTr("取消"); onClicked: clearConfirmation.close() }
            Button { objectName: "confirmClearSequenceCache"; text: qsTr("清理"); enabled: !dialog.projects.audioIoBusy
                onClicked: { dialog.preview.clearCache(); clearConfirmation.close() } }
        }
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; dialog.preview.reset() } }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close()
        }
    }
    Connections {
        target: dialog.preview
        function onChanged() {
            if (dialog.preview.status === "confirmation_required") {
                limitedConsent.checked = false
                Qt.callLater(function() { if (dialog.visible) FocusNavigation.reveal(limitedConsent) })
            }
            // 首次播放显示画面；后续定位、继续和循环不抢走用户正在操作的位置。
            if (dialog.visible && dialog.preview.status === "playing" && !dialog.initialPictureRevealed) {
                dialog.initialPictureRevealed = true
                Qt.callLater(function() { if (dialog.visible) FocusNavigation.reveal(pictureArea) })
            }
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; objectName: "sequencePreviewScroll"; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: dialog.multicamGroupId.length ? qsTr("%1\n同时显示各机位与选段输出，忽略轨道的画面隐藏开关。仅试听选定的参考声音，临时解除其静音并保留音量，不使用对白避让。保存的剪辑和静音设置不变。")
                        .arg((dialog.previewPlan.multicam || {}).name || "")
                        : qsTr("%1 · %2\n播放当前剪辑中可见的画面和未静音的声音。视频自带音轨需要单独作为声音片段添加。")
                        .arg(dialog.baseline.sequence ? dialog.baseline.sequence.name : "").arg(dialog.baseline.sequence ? dialog.baseline.sequence.language : "") }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("起始帧（包含，首帧为 0）") }
                TextField { id: first; objectName: "sequencePreviewFirst"; Layout.fillWidth: true; Accessible.name: qsTr("预览起始帧"); enabled: !dialog.preview.busy && !dialog.stale; onTextEdited: dialog.inspect() }
                Label { text: dialog.multicamGroupId.length ? qsTr("结束帧（不包含，留空到共同区间末尾）") : qsTr("结束帧（不包含，留空到剪辑末尾）") }
                TextField { id: last; objectName: "sequencePreviewLast"; Layout.fillWidth: true; Accessible.name: qsTr("预览结束帧"); enabled: !dialog.preview.busy && !dialog.stale; onTextEdited: dialog.inspect() }
                Label { text: qsTr("预览长边（只影响本次显示）") }
                ComboBox { id: extent; objectName: "sequencePreviewExtent"; model: [320, 640, 1280]; currentIndex: 1; Layout.fillWidth: true
                    Accessible.name: qsTr("预览长边规格"); enabled: !dialog.preview.busy && !dialog.stale; onActivated: dialog.inspect() }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: qsTr("预览短边取最近整数像素，显示仍按版本画幅；极窄画幅的细节会受限，可提高预览规格。版本原尺寸不变。") }
                CheckBox { id: reuse; objectName: "sequencePreviewReuseCache"; text: qsTr("保留并复用本机画面预览缓存"); Accessible.name: text
                    enabled: !dialog.preview.busy && !dialog.stale; onToggled: dialog.inspect() }
                CheckBox { id: videoProxies; objectName: "sequencePreviewVideoProxies"; text: qsTr("使用已核验的视频代理"); Accessible.name: text
                    enabled: !dialog.preview.busy && !dialog.stale; onToggled: dialog.inspect() }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: videoProxies.checked ? qsTr("本次选择代理：视频流需先在“视频代理”中生成。代理缺失、失效或原件无法核验时停止本次预览；可停止后取消此选项，用相同区间重新查看原件。声音和字幕保持原来源。")
                        : qsTr("本次选择原件：不依赖代理文件。停止后可切换来源并用相同区间重新预览；切换不会改变剪辑或历史。") }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: qsTr("启用画面缓存后，预览会留在此电脑，最多 4 GiB，可跨次复用；声音仍重新准备。取消画面缓存可按所选原件或代理重新渲染。两种来源的缓存分别核验。") }
                Button { objectName: "clearSequencePreviewCache"; text: qsTr("清理预览缓存…"); enabled: !dialog.projects.audioIoBusy
                    onClicked: clearConfirmation.open() }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: Boolean(dialog.previewPlan.fontRendering)
                    text: qsTr("此版本包含标题，按本机可用字体重新绘制，不复用持久画面缓存。缺失字体会停止预览；文字超出文本框时会换行并裁切，请检查实际结果。") }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E6BD74"; textFormat: Text.PlainText
                    text: dialog.stale ? qsTr("作品已变化，请重新打开预览。") : !dialog.previewPlan.ready ? (dialog.previewPlan.error || "")
                        : qsTr("从 %1 秒开始，预览 %2 秒；显示 %3×%4，画面副本约 %5 MiB。准备完成后播放；超出容量时可缩短区间或降低规格。")
                            .arg(dialog.previewPlan.startSeconds.toFixed(3)).arg(dialog.previewPlan.durationSeconds.toFixed(3))
                            .arg(dialog.previewPlan.width).arg(dialog.previewPlan.height).arg((dialog.previewPlan.pictureBytes / 1048576).toFixed(1)) }
                Rectangle {
                    id: pictureArea; objectName: "sequencePictureArea"; Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(300, scroll.height * .55); color: "#101114"
                    Image { id: previewImage; objectName: "sequencePreviewImage"; anchors.centerIn: parent; fillMode: Image.Stretch; cache: false
                        readonly property real displayAspect: ((dialog.baseline.sequence || {}).width || 1) / ((dialog.baseline.sequence || {}).height || 1)
                        width: Math.min(parent.width, parent.height * displayAspect)
                        height: width / displayAspect
                        source: dialog.preview.frameAvailable ? "image://sequence-preview/frame-" + dialog.preview.frameRevision : ""
                        Repeater {
                            model: (dialog.previewPlan.multicam || {}).tiles || []
                            Rectangle {
                                required property var modelData
                                required property int index
                                x: modelData.x * previewImage.width / dialog.previewPlan.width
                                y: modelData.y * previewImage.height / dialog.previewPlan.height
                                width: modelData.width * previewImage.width / dialog.previewPlan.width
                                height: modelData.height * previewImage.height / dialog.previewPlan.height
                                color: "transparent"; border.width: 1
                                border.color: modelData.cameraId.length && dialog.selectedCameraId === modelData.cameraId ? "#C49A57" : "#3A3D42"
                                ToolButton { objectName: "multicamTile" + parent.index; width: parent.width; height: Math.min(28, parent.height)
                                    text: parent.modelData.label; Accessible.name: text + qsTr("，当前序列时刻")
                                    enabled: parent.modelData.cameraId.length > 0 && !dialog.stale
                                    onClicked: dialog.selectedCameraId = parent.modelData.cameraId
                                    background: Rectangle { color: "#C01E2023" }
                                    contentItem: Label { text: parent.text; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; color: "#ECEDEF"; elide: Text.ElideRight }
                                }
                            }
                        }
                    }
                    Label { anchors.centerIn: parent; visible: !dialog.preview.frameAvailable; color: "#A5A8AE"; text: qsTr("预览画面") }
                }
                Label { objectName: "sequencePreviewPosition"; text: qsTr("序列位置：第 %1 帧 · %2 秒").arg(dialog.preview.positionFrame).arg(dialog.preview.positionSeconds.toFixed(3)); Accessible.name: text }
                Label { text: qsTr("当前字幕"); visible: dialog.preview.activeSubtitles.length > 0 }
                Column {
                    objectName: "sequenceActiveSubtitles"; Layout.fillWidth: true; spacing: 4
                    // 实际字幕已在画面中合成；下方正文供阅读与辅助技术使用，不再次覆盖画面。
                    Repeater {
                        model: dialog.preview.activeSubtitles
                        Rectangle {
                            required property var modelData
                            width: parent.width; height: caption.implicitHeight + 12; color: "#D0101114"
                            Label { id: caption; anchors.centerIn: parent; width: parent.width - 16; textFormat: Text.PlainText
                                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: "#FFFFFF"; text: modelData.text; Accessible.name: text }
                        }
                    }
                }
                SequenceScopesPanel { Layout.fillWidth: true; scopes: dialog.preview.scopes; multicam: dialog.multicamGroupId.length > 0 }
                ColumnLayout {
                    Layout.fillWidth: true; visible: dialog.multicamGroupId.length > 0
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("预览中可选择机位并标记区间，停止后返回选段窗口确认保存。选段输出格用于对照当前已保存的切换结果；黑场表示该时刻没有输出片段。") }
                    ComboBox { objectName: "multicamPreviewCamera"; Layout.fillWidth: true; model: dialog.cameraTiles; textRole: "label"; Accessible.name: qsTr("预览选择的机位")
                        currentIndex: model.findIndex(function(item) { return item.cameraId === dialog.selectedCameraId }); enabled: !dialog.stale
                        onActivated: dialog.selectedCameraId = (model[currentIndex] || {}).cameraId || "" }
                    RowLayout {
                        Button { objectName: "multicamMarkIn"; text: qsTr("当前帧作为入点"); enabled: dialog.preview.frameAvailable && !dialog.stale
                            onClicked: dialog.selectionFirst = String(dialog.preview.positionFrame) }
                        Button { objectName: "multicamMarkOut"; text: qsTr("包含当前帧作为出点"); enabled: dialog.preview.frameAvailable && !dialog.stale
                            onClicked: dialog.selectionEnd = String(dialog.preview.positionFrame + 1) }
                    }
                    Label { objectName: "multicamPreviewSelection"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("待选区间：[%1, %2)，结束帧不包含。").arg(dialog.selectionFirst).arg(dialog.selectionEnd) }
                    Button { objectName: "returnMulticamSelection"; text: qsTr("返回选段确认…"); Accessible.name: text
                        enabled: !dialog.preview.busy && !dialog.stale && Boolean(dialog.previewPlan.ready) && dialog.selectedCameraId.length > 0
                            && Number(dialog.selectionFirst) >= dialog.previewPlan.firstFrame && Number(dialog.selectionEnd) <= dialog.previewPlan.endFrame
                            && Number(dialog.selectionEnd) > Number(dialog.selectionFirst)
                        onClicked: { dialog.selectionRequested(dialog.multicamGroupId, dialog.selectedCameraId, dialog.selectionFirst, dialog.selectionEnd); dialog.close() } }
                }
                ColumnLayout {
                    Layout.fillWidth: true; visible: Boolean(dialog.preview.report.compatibility)
                    Repeater {
                        model: (dialog.preview.report.compatibility || {}).sources || []
                        delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            text: modelData.sourceName + " · " + modelData.statusLabel + "\n" + modelData.description }
                    }
                    CheckBox { id: limitedConsent; objectName: "acceptLimitedSequencePreview"; Layout.fillWidth: true
                        visible: dialog.preview.status === "confirmation_required"
                        text: qsTr("已查看本次素材的处理限制，确认继续预览"); Accessible.name: text
                        contentItem: Label { text: parent.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; leftPadding: 40 } }
                    Button { objectName: "confirmLimitedSequencePreview"; visible: dialog.preview.status === "confirmation_required"
                        text: qsTr("确认并重新核验原件"); Accessible.name: text; enabled: limitedConsent.checked && !dialog.stale
                        onClicked: dialog.preview.confirmLimited((dialog.preview.report.compatibility || {}).digest || "", limitedConsent.checked) }
                }
                ComboBox {
                    id: positionMode; objectName: "sequencePreviewPositionMode"; Layout.fillWidth: true
                    model: [qsTr("帧数"), qsTr("NDF 非丢帧时间码"), qsTr("DF 丢帧时间码（29.97/59.94）")]
                    Accessible.name: qsTr("预览定位输入模式")
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: {
                        if (dialog.preview.positionFrame < 0 || !dialog.baseline.sequence) return qsTr("准备后可定位及逐帧查看。")
                        var rate = dialog.baseline.sequence.frameRate
                        var mode = ["frames", "ndf", "df"][positionMode.currentIndex]
                        var value = dialog.projects.convertSequencePosition(String(dialog.preview.positionFrame), rate.numerator, rate.denominator, "frames", mode)
                        return value.ok ? qsTr("当前位置（%1）：%2").arg(mode.toUpperCase()).arg(value.text) : value.error
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField { id: seekPosition; objectName: "sequencePreviewSeekPosition"; Layout.fillWidth: true; placeholderText: qsTr("输入目标帧或时间码"); Accessible.name: qsTr("预览目标位置") }
                    Button {
                        objectName: "seekSequencePreview"; text: qsTr("定位")
                        enabled: dialog.preview.status === "playing" || dialog.preview.status === "paused"
                        onClicked: {
                            var rate = dialog.baseline.sequence.frameRate
                            var value = dialog.projects.convertSequencePosition(seekPosition.text, rate.numerator, rate.denominator,
                                ["frames", "ndf", "df"][positionMode.currentIndex], "frames")
                            if (!value.ok) { dialog.localError = value.error; return }
                            dialog.localError = dialog.preview.seekFrame(value.frame) ? "" : dialog.preview.message
                        }
                    }
                }
                RowLayout {
                    Button { objectName: "previousSequenceFrame"; text: qsTr("上一帧"); enabled: dialog.preview.status === "playing" || dialog.preview.status === "paused"; onClicked: dialog.preview.stepFrame(-1) }
                    Button { objectName: "nextSequenceFrame"; text: qsTr("下一帧"); enabled: dialog.preview.status === "playing" || dialog.preview.status === "paused"; onClicked: dialog.preview.stepFrame(1) }
                    CheckBox { objectName: "loopSequencePreview"; text: qsTr("循环本次区间"); Accessible.name: text; onToggled: dialog.preview.setLoop(checked) }
                }
                Label { visible: dialog.localError.length > 0; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#FFB4A9"; text: dialog.localError; textFormat: Text.PlainText }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E6BD74"; textFormat: Text.PlainText
                    text: dialog.previewPlan.subtitles ? (dialog.previewPlan.subtitles.issues || []).map(function(i) { return i.message }).join("\n") : "" }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    visible: Boolean(dialog.previewPlan.subtitles && dialog.previewPlan.subtitles.hiddenBindings)
                    text: qsTr("当前隐藏 %1 条字幕关联，可在“字幕关联”中恢复显示。").arg(dialog.previewPlan.subtitles ? dialog.previewPlan.subtitles.hiddenBindings || 0 : 0) }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.preview.message; Accessible.name: text }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    visible: (dialog.previewPlan.duckedClips || 0) > 0
                    text: qsTr("%1 个声音片段沿用对白避让：对白期间降至 25%，前后各过渡 20 毫秒。只按未静音对白的放置范围处理，实际清晰度请试听。增强或静音可在片段中调整，避让开关在音乐与音效中调整。").arg(dialog.previewPlan.duckedClips || 0) }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#FFCE85"
                    visible: text.length > 0; text: (dialog.previewPlan.sourceIssues || []).map(function(i) { return i.message }).join("\n") }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: Boolean(dialog.preview.report.playbackCompleted); textFormat: Text.PlainText
                    text: qsTr("播放完成。声音峰值 %1，限幅采样 %2；播放期间跨过 %3 帧画面。若画面跳动，可降低预览规格后重试。")
                        .arg((dialog.preview.report.peak || 0).toFixed(4)).arg(dialog.preview.report.clippedSamples || 0).arg(dialog.preview.report.skippedVideoFrames || 0) }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: Boolean(dialog.preview.report.playbackCompleted && reuse.checked)
                    text: qsTr("画面缓存：复用 %1 块，新建 %2 块，损坏后重建 %3 块；未能保留 %4 块（已重新渲染）。")
                        .arg((dialog.preview.report.pictureCache || {}).hit || 0).arg((dialog.preview.report.pictureCache || {}).stored || 0)
                        .arg((dialog.preview.report.pictureCache || {}).rebuilt || 0).arg((dialog.preview.report.pictureCache || {}).unavailable || 0) }
                Label { objectName: "sequencePreviewSourceMode"; Layout.fillWidth: true; wrapMode: Text.Wrap
                    visible: Boolean(dialog.preview.report.videoSourceMode)
                    text: dialog.preview.report.videoSourceMode === "proxy" ? qsTr("本次已使用视频代理；原件和代理对应关系核验通过。") : qsTr("本次已使用原件。") }
                Repeater {
                    model: dialog.preview.report.videoProxies || []
                    delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: modelData.sourceName + "\n" + modelData.description }
                }
            }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "startSequencePreview"; text: qsTr("准备并播放"); enabled: !dialog.projects.audioIoBusy && !dialog.stale; onClicked: dialog.start() }
        Button { objectName: "pauseSequencePreview"; text: dialog.preview.status === "paused" ? qsTr("继续") : qsTr("暂停")
            enabled: dialog.preview.status === "playing" || dialog.preview.status === "paused"; onClicked: dialog.preview.pause(dialog.preview.status !== "paused") }
        Button { objectName: "stopSequencePreview"; text: qsTr("停止"); enabled: dialog.preview.busy; onClicked: dialog.preview.cancel() }
        Button { text: qsTr("关闭"); onClicked: dialog.close() }
    }
}
