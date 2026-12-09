import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "sequenceExportDialog"
    required property var projects
    required property var exporter
    property var baseline: ({})
    property var planView: ({})
    property int maximumDimension: 1080
    property int rateNumerator: 25
    property int rateDenominator: 1
    property int audioChannels: 2
    property int videoBitrate: 8000000
    property bool reviewedLimited: false
    readonly property var sequence: baseline.sequence || ({})
    readonly property var exportReport: exporter.report || ({})
    readonly property var compatibility: exportReport.compatibility || ({})
    readonly property bool planReady: Boolean(planView.ready)
    readonly property bool settingsEditable: !exporter.busy && exporter.status !== "preview"
        && exporter.status !== "confirmation_required" && exporter.status !== "rendering" && exporter.status !== "completed"

    title: qsTr("成片输出与复核")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(820, parent.width - 32)
    height: Math.min(790, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    ListModel { id: rateChoices }
    readonly property var dimensionChoices: [
        {label: qsTr("720 长边"), value: 720}, {label: qsTr("1080 长边"), value: 1080},
        {label: qsTr("1440 长边"), value: 1440}, {label: qsTr("2160 长边"), value: 2160},
        {label: qsTr("3840 长边（UHD 像素上限）"), value: 3840}]
    readonly property var qualityChoices: [
        {label: qsTr("4 Mb/s · 较小文件"), value: 4000000}, {label: qsTr("8 Mb/s · 平衡"), value: 8000000},
        {label: qsTr("16 Mb/s · 较高码率"), value: 16000000}, {label: qsTr("32 Mb/s · 高码率"), value: 32000000}]

    function options() {
        return {maximumDimension: maximumDimension, rateNumerator: rateNumerator, rateDenominator: rateDenominator,
            audioChannels: audioChannels, videoBitrate: videoBitrate}
    }
    function updatePlan() {
        planView = exporter.plan(baseline, options())
    }
    function addRate(numerator, denominator, label) {
        for (var i = 0; i < rateChoices.count; ++i) {
            var row = rateChoices.get(i)
            if (row.numerator === numerator && row.denominator === denominator) return
        }
        rateChoices.append({numerator: numerator, denominator: denominator, label: label})
    }
    function selectedRateIndex() {
        for (var i = 0; i < rateChoices.count; ++i) {
            var row = rateChoices.get(i)
            if (row.numerator === rateNumerator && row.denominator === rateDenominator) return i
        }
        return 0
    }
    function showExport(state) {
        if (exporter.busy) return
        exporter.reset()
        baseline = state
        reviewedLimited = false
        exportAcknowledgement.checked = false
        maximumDimension = 1080
        audioChannels = 2
        videoBitrate = 8000000
        rateChoices.clear()
        var sourceRate = sequence.frameRate || ({numerator: 25, denominator: 1})
        if (sourceRate.numerator <= 60 * sourceRate.denominator)
            addRate(sourceRate.numerator, sourceRate.denominator,
                qsTr("跟随剪辑版本 · %1/%2 fps").arg(sourceRate.numerator).arg(sourceRate.denominator))
        var supported = [
            {n: 24000, d: 1001, label: "23.976 fps"}, {n: 24, d: 1, label: "24 fps"}, {n: 25, d: 1, label: "25 fps"},
            {n: 30000, d: 1001, label: "29.97 fps"}, {n: 30, d: 1, label: "30 fps"}, {n: 50, d: 1, label: "50 fps"},
            {n: 60000, d: 1001, label: "59.94 fps"}, {n: 60, d: 1, label: "60 fps"}]
        for (var j = 0; j < supported.length; ++j) addRate(supported[j].n, supported[j].d, supported[j].label)
        rateNumerator = sourceRate.numerator
        rateDenominator = sourceRate.denominator
        var defaultRateFound = false
        for (var k = 0; k < rateChoices.count; ++k) {
            var choice = rateChoices.get(k)
            if (choice.numerator === rateNumerator && choice.denominator === rateDenominator) defaultRateFound = true
        }
        if (!defaultRateFound && rateChoices.count > 0) {
            rateNumerator = rateChoices.get(0).numerator
            rateDenominator = rateChoices.get(0).denominator
        }
        updatePlan()
        open()
    }

    onClosed: {
        if (exporter.busy) exporter.cancel()
        else exporter.reset()
        outputDialog.close(); audioOutputDialog.close()
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }

    contentItem: ColumnLayout {
        spacing: 10
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                width: scroll.availableWidth
                spacing: 10
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("导出前会重新核验当前剪辑版本、每个原素材及其完整时间范围。视频成片支持 MP4/H.264 + AAC、Rec.709，并经独立完整解码后发布；另可导出 48 kHz PCM WAV 完整混音。原件和剪辑版本保持不变。")
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    Label { text: qsTr("画面长边上限") }
                    ComboBox {
                        id: dimensionChoice
                        objectName: "sequenceExportDimension"
                        Layout.fillWidth: true
                        model: dialog.dimensionChoices
                        textRole: "label"
                        Accessible.name: qsTr("输出画面长边上限")
                        currentIndex: Math.max(0, dialog.dimensionChoices.findIndex(function(row) { return row.value === dialog.maximumDimension }))
                        enabled: dialog.settingsEditable
                        onActivated: function(index) { dialog.maximumDimension = model[index].value; dialog.updatePlan() }
                    }
                    Label { text: qsTr("输出帧率") }
                    ComboBox {
                        id: rateChoice
                        objectName: "sequenceExportFrameRate"
                        Layout.fillWidth: true
                        model: rateChoices
                        textRole: "label"
                        Accessible.name: qsTr("输出帧率")
                        currentIndex: dialog.selectedRateIndex()
                        enabled: dialog.settingsEditable
                        onActivated: function(index) { var row = rateChoices.get(index); dialog.rateNumerator = row.numerator; dialog.rateDenominator = row.denominator; dialog.updatePlan() }
                    }
                    Label { text: qsTr("声音声道") }
                    ComboBox {
                        id: channelsChoice
                        objectName: "sequenceExportChannels"
                        Layout.fillWidth: true
                        model: [qsTr("单声道"), qsTr("立体声")]
                        currentIndex: dialog.audioChannels === 1 ? 0 : 1
                        Accessible.name: qsTr("输出声音声道")
                        enabled: dialog.settingsEditable
                        onActivated: function(index) { dialog.audioChannels = index + 1; dialog.updatePlan() }
                    }
                    Label { text: qsTr("H.264 目标码率") }
                    ComboBox {
                        id: qualityChoice
                        objectName: "sequenceExportBitrate"
                        Layout.fillWidth: true
                        model: dialog.qualityChoices
                        textRole: "label"
                        currentIndex: Math.max(0, dialog.qualityChoices.findIndex(function(row) { return row.value === dialog.videoBitrate }))
                        Accessible.name: qsTr("视频质量目标码率")
                        enabled: dialog.settingsEditable
                        onActivated: function(index) { dialog.videoBitrate = model[index].value; dialog.updatePlan() }
                    }
                }
                Label {
                    objectName: "sequenceExportPlan"
                    Layout.fillWidth: true
                    visible: dialog.planReady
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: qsTr("预计输出 %1×%2，%3/%4 fps，%5 帧；AAC 48 kHz、%6 声道、%7 个采样。视频目标码率 %8 Mb/s。")
                        .arg(planView.width).arg(planView.height).arg(planView.frameRateNumerator).arg(planView.frameRateDenominator)
                        .arg(planView.frameCount).arg(planView.audioChannels).arg(planView.audioSampleCount)
                        .arg((planView.videoBitrate / 1000000).toFixed(1))
                }
                Repeater {
                    model: dialog.planReady ? (planView.notices || []) : []
                    delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; text: "• " + modelData }
                }
                Label {
                    objectName: "sequenceExportPlanError"
                    Layout.fillWidth: true
                    visible: !dialog.planReady && Boolean(planView.error)
                    wrapMode: Text.Wrap
                    color: "#E6BD74"
                    text: planView.error || ""
                }
                Button {
                    objectName: "prepareSequenceExport"
                    text: qsTr("读取并核验完整来源")
                    Accessible.name: text
                    visible: dialog.settingsEditable && dialog.planReady
                    enabled: !dialog.projects.audioIoBusy
                    onClicked: { dialog.reviewedLimited = false; dialog.exporter.prepare(dialog.baseline, dialog.options()) }
                }
                Label {
                    objectName: "sequenceExportStatus"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    color: exporter.status === "failed" || exporter.status === "stale" ? "#E6BD74" : "#ECEDEF"
                    text: exporter.message || ""
                }
                ProgressBar {
                    objectName: "sequenceExportProgress"
                    Layout.fillWidth: true
                    visible: exporter.busy || exporter.status === "completed"
                    from: 0; to: 100; value: exporter.progress
                    Accessible.name: qsTr("成片导出进度")
                }
                Label {
                    Layout.fillWidth: true
                    visible: exporter.status === "checking"
                    wrapMode: Text.Wrap
                    text: qsTr("检查涵盖完整选定素材和时间线。可取消；取消或错误不会发布部分文件。")
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: exporter.status === "preview" || exporter.status === "confirmation_required"
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("已按版本修订 %1 核验 %2 个实际来源。授权状态仅来自作品登记，导出不会替你推断授权。")
                            .arg(exportReport.revisionId || "").arg((exportReport.sources || []).length)
                    }
                    Repeater {
                        model: exportReport.sources || []
                        delegate: Label {
                            required property var modelData
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: qsTr("%1 · %2 · 授权登记：%3 · 摘要：%4")
                                .arg(modelData.sourceName).arg(modelData.mediaType).arg(modelData.rightsStatus)
                                .arg((modelData.sourceSha256 || "").slice(0, 16))
                        }
                    }
                    Repeater {
                        model: compatibility.sources || []
                        delegate: Label {
                            required property var modelData
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            color: modelData.requiresConfirmation ? "#E6BD74" : "#ECEDEF"
                            text: qsTr("%1 · %2\n%3")
                                .arg(modelData.sourceName).arg(modelData.statusLabel).arg(modelData.description || "")
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: Boolean(compatibility.requiresConfirmation)
                        wrapMode: Text.Wrap
                        color: "#E6BD74"
                        text: qsTr("有限支持来源必须逐项查看上方属性和处理限制。确认仅绑定当前原件摘要、版本修订和本次输出规格。")
                    }
                    CheckBox {
                        id: limitedCheck
                        objectName: "sequenceExportLimitedReview"
                        visible: Boolean(compatibility.requiresConfirmation) && exporter.status === "confirmation_required"
                        text: qsTr("我已逐项查看有限支持来源、转换影响及登记的授权状态")
                        Accessible.name: text
                        onToggled: dialog.reviewedLimited = checked
                    }
                    Button {
                        objectName: "confirmSequenceExportLimited"
                        visible: Boolean(compatibility.requiresConfirmation) && exporter.status === "confirmation_required"
                        enabled: dialog.reviewedLimited && !exporter.busy
                        text: qsTr("确认这些有限支持来源")
                        Accessible.name: text
                        onClicked: {
                            if (exporter.confirmLimited(compatibility.digest, true)) {
                                dialog.reviewedLimited = false
                                limitedCheck.checked = false
                            }
                        }
                    }
                    Repeater {
                        model: planView.notices || []
                        delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E6BD74"; text: "• " + modelData }
                    }
                    CheckBox {
                        id: exportAcknowledgement
                        objectName: "sequenceExportAcknowledgement"
                        visible: exporter.status === "preview"
                        text: qsTr("我已检查输出规格、画幅／帧率转换影响和来源／授权登记；理解这不是无损或批量转换")
                        Accessible.name: text
                        onToggled: exporter.setAcknowledged(checked)
                    }
                    Button {
                        objectName: "chooseSequenceExportDestination"
                        visible: exporter.status === "preview"
                        enabled: exporter.canExport
                        text: qsTr("选择新 MP4 文件并开始导出…")
                        Accessible.name: text
                        onClicked: outputDialog.open()
                    }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: exporter.canExportAudio
                        text: qsTr("也可将完整时间线的轨道混音导出为 48 kHz PCM WAV（16 位、版本声道数）；此操作不经过 MP4/AAC 压缩，并附加来源与授权登记摘要。") }
                    Button { objectName: "chooseSequenceAudioExportDestination"; visible: exporter.canExportAudio
                        enabled: exporter.canExportAudio; text: qsTr("导出完整混音为 PCM WAV…"); Accessible.name: text
                        onClicked: audioOutputDialog.open() }
                }
                Label {
                    Layout.fillWidth: true
                    visible: exporter.status === "completed"
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: exportReport.container === "wav"
                        ? qsTr("声音文件：%1\n来源记录：%2\nPCM WAV：%3 Hz、%4 声道、%5 个 16 位采样。")
                            .arg(exportReport.outputPath || "").arg(exportReport.manifestPath || "")
                            .arg(exportReport.audioSampleRate || 0).arg(exportReport.audioChannels || 0).arg(exportReport.audioSampleCount || 0)
                        : qsTr("成片：%1\n来源记录：%2\n视频帧／音频采样／Rec.709 均已独立完整解码复核。")
                            .arg(exportReport.outputPath || "").arg(exportReport.manifestPath || "")
                }
            }
        }
    }

    footer: DialogButtonBox {
        alignment: Qt.AlignRight
        Button {
            objectName: "cancelSequenceExport"
            visible: exporter.busy
            text: qsTr("取消任务")
            Accessible.name: text
            onClicked: exporter.cancel()
        }
        Button {
            objectName: "closeSequenceExport"
            text: qsTr("关闭")
            Accessible.name: text
            onClicked: dialog.close()
        }
    }

    FileDialog {
        id: outputDialog
        objectName: "sequenceExportFileDialog"
        title: qsTr("选择新 MP4 成片路径")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("MP4 成片 (*.mp4)")]
        onAccepted: dialog.exporter.exportTo(selectedFile)
    }
    FileDialog { id: audioOutputDialog; objectName: "sequenceAudioExportFileDialog"
        title: qsTr("选择新 PCM WAV 混音输出路径"); fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("PCM WAV (*.wav)")]
        onAccepted: dialog.exporter.exportAudioTo(selectedFile)
    }
}
