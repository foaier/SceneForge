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
    title: qsTr("多镜头音画预览")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(960, parent.width - 32); height: Math.min(850, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showPreview(value) {
        if (preview.busy) return
        preview.reset(); baseline = value; stale = false
        first.text = "0"; last.text = ""; extent.currentIndex = 1; inspect(); open()
    }
    function inspect() {
        if (preview.busy) return
        preview.reset()
        if (!first.text.trim().length) { previewPlan = {ready:false, error:qsTr("请填写起始帧，首帧为 0。")}; return }
        previewPlan = preview.plan(baseline, Number(first.text), last.text.trim().length ? Number(last.text) : -1, extent.model[extent.currentIndex])
    }
    function start() {
        inspect()
        if (previewPlan.ready) preview.start(baseline, previewPlan.firstFrame, previewPlan.endFrame, extent.model[extent.currentIndex], reuse.checked)
    }
    onClosed: { clearConfirmation.close(); preview.reset() }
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
            if (dialog.visible && dialog.preview.status === "playing") Qt.callLater(function() { FocusNavigation.reveal(pictureArea) })
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("%1 · %2\n播放当前剪辑中可见的画面和未静音的声音。视频自带音轨需要单独作为声音片段添加。")
                        .arg(dialog.baseline.sequence ? dialog.baseline.sequence.name : "").arg(dialog.baseline.sequence ? dialog.baseline.sequence.language : "") }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("起始帧（包含，首帧为 0）") }
                TextField { id: first; objectName: "sequencePreviewFirst"; Layout.fillWidth: true; Accessible.name: qsTr("预览起始帧"); enabled: !dialog.preview.busy && !dialog.stale; onTextEdited: dialog.inspect() }
                Label { text: qsTr("结束帧（不包含，留空到剪辑末尾）") }
                TextField { id: last; objectName: "sequencePreviewLast"; Layout.fillWidth: true; Accessible.name: qsTr("预览结束帧"); enabled: !dialog.preview.busy && !dialog.stale; onTextEdited: dialog.inspect() }
                Label { text: qsTr("预览长边（只影响本次显示）") }
                ComboBox { id: extent; objectName: "sequencePreviewExtent"; model: [320, 640, 1280]; currentIndex: 1; Layout.fillWidth: true
                    Accessible.name: qsTr("预览长边规格"); enabled: !dialog.preview.busy && !dialog.stale; onActivated: dialog.inspect() }
                CheckBox { id: reuse; objectName: "sequencePreviewReuseCache"; text: qsTr("保留并复用本机画面预览缓存"); Accessible.name: text
                    enabled: !dialog.preview.busy && !dialog.stale; onToggled: dialog.inspect() }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: qsTr("启用后，预览画面会留在此电脑，最多 4 GiB，可跨次复用；声音仍重新准备。取消勾选可从原件重新生成本次预览。") }
                Button { objectName: "clearSequencePreviewCache"; text: qsTr("清理预览缓存…"); enabled: !dialog.projects.audioIoBusy
                    onClicked: clearConfirmation.open() }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E6BD74"; textFormat: Text.PlainText
                    text: dialog.stale ? qsTr("作品已变化，请重新打开预览。") : !dialog.previewPlan.ready ? (dialog.previewPlan.error || "")
                        : qsTr("从 %1 秒开始，预览 %2 秒；显示 %3×%4，画面副本约 %5 MiB。准备完成后播放；超出容量时可缩短区间或降低规格。")
                            .arg(dialog.previewPlan.startSeconds.toFixed(3)).arg(dialog.previewPlan.durationSeconds.toFixed(3))
                            .arg(dialog.previewPlan.width).arg(dialog.previewPlan.height).arg((dialog.previewPlan.pictureBytes / 1048576).toFixed(1)) }
                Rectangle {
                    id: pictureArea; objectName: "sequencePictureArea"; Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(300, scroll.height * .55); color: "#101114"
                    Image { anchors.fill: parent; fillMode: Image.PreserveAspectFit; cache: false
                        source: dialog.preview.frameAvailable ? "image://sequence-preview/frame-" + dialog.preview.frameRevision : "" }
                    Label { anchors.centerIn: parent; visible: !dialog.preview.frameAvailable; color: "#A5A8AE"; text: qsTr("预览画面") }
                    Column {
                        objectName: "sequenceActiveSubtitles"; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                        anchors.horizontalCenter: parent.horizontalCenter; width: parent.width * .9; spacing: 4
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
                }
                Label { objectName: "sequencePreviewPosition"; text: qsTr("序列位置：%1 秒").arg(dialog.preview.positionSeconds.toFixed(3)); Accessible.name: text }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E6BD74"; textFormat: Text.PlainText
                    text: dialog.previewPlan.subtitles ? (dialog.previewPlan.subtitles.issues || []).map(function(i) { return i.message }).join("\n") : "" }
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
                    text: qsTr("画面缓存：复用 %1 块，新建 %2 块，损坏后重建 %3 块；未能保留 %4 块（已从原件预览）。")
                        .arg((dialog.preview.report.pictureCache || {}).hit || 0).arg((dialog.preview.report.pictureCache || {}).stored || 0)
                        .arg((dialog.preview.report.pictureCache || {}).rebuilt || 0).arg((dialog.preview.report.pictureCache || {}).unavailable || 0) }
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
