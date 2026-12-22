import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "Forge"

Dialog {
    id: dialog
    objectName: "sequenceExportDialog"
    required property var projects
    required property var exporter
    property var baseline: ({})
    property var planView: ({})
    property int maximumDimension: 1920
    property int rateNumerator: 30
    property int rateDenominator: 1
    property int audioChannels: 2
    property int videoBitrate: 8000000
    property string outputProfile: "mp4_h264"
    property bool reviewedLimited: false
    property var deliveryPresets: []
    property var deliveryWorkspace: ({})
    property string deliveryPresetId: ""
    signal locateDeliveryFinding(var baseline, double frame, string objectId)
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

    ListModel { id: rateChoices }
    readonly property var dimensionChoices: [
        {label: qsTr("720 长边"), value: 720}, {label: qsTr("1080 长边"), value: 1080},
        {label: qsTr("1440 长边"), value: 1440}, {label: qsTr("2160 长边"), value: 2160},
        {label: qsTr("1920 长边（1080 横屏／竖屏）"), value: 1920},
        {label: qsTr("3840 长边（UHD 像素上限）"), value: 3840}]
    readonly property var qualityChoices: [
        {label: qsTr("4 Mb/s · 较小文件"), value: 4000000}, {label: qsTr("8 Mb/s · 平衡"), value: 8000000},
        {label: qsTr("16 Mb/s · 较高码率"), value: 16000000}, {label: qsTr("32 Mb/s · 高码率"), value: 32000000}]

    function options() {
        return {maximumDimension: maximumDimension, rateNumerator: rateNumerator, rateDenominator: rateDenominator,
            audioChannels: audioChannels, videoBitrate: videoBitrate, profile: outputProfile,
            deliveryPresetId: deliveryPresetId, deliveryRegion: deliveryRegion.text,
            deliveryContentType: deliveryContentType.text, includeSubtitles: includeSubtitles.checked,
            includeAudio: includeAudio.checked, includeGraphics: includeGraphics.checked,
            includeCheckSummary: includeCheckSummary.checked,
            requiredFileLabel: requiredFileLabel.checked, requiredVisibleLabel: requiredVisibleLabel.checked,
            includeFileLabel: includeFileLabel.checked, includeVisibleLabel: includeVisibleLabel.checked,
            labelRequirementSource: labelRequirementSource.text, labelPosition: labelPosition.currentIndex === 1 ? "bottom" : "top"}
    }
    function updatePlan() {
        planView = exporter.plan(baseline, options())
        if (baseline.sequence) deliveryWorkspace = exporter.deliveryHistory(baseline, options())
    }
    function addRate(numerator, denominator, label) {
        for (var i = 0; i < rateChoices.count; ++i) {
            var row = rateChoices.get(i)
            if (row.numerator === numerator && row.denominator === denominator) return
        }
        rateChoices.append({numerator: numerator, denominator: denominator, label: label})
    }
    function historyText(entry) {
        var target = (entry.basis || {}).target || ({})
        var output = target.output || ({})
        var lines = [qsTr("检查时间：%1").arg(entry.checkedAt || entry.recordedAt),
            qsTr("地区：%1；平台：%2；内容：%3").arg(target.region || "").arg(target.platform || "").arg(target.contentType || ""),
            qsTr("版本：%1；修订：%2").arg(entry.versionId).arg(entry.revisionId),
            qsTr("输出：%1×%2；%3/%4 fps").arg(output.width || "").arg(output.height || "").arg(output.rateNumerator || "").arg(output.rateDenominator || "")]
        for (var field of ((target.preset || {}).fields || []))
            lines.push(field.field + "：" + field.value + " · " + field.status + " · " + field.source)
        for (var source of ((entry.basis || {}).sources || []))
            lines.push(qsTr("来源：%1；授权：%2").arg(source.sourceName || source.source || source.id).arg(source.rightsStatus || qsTr("未知")))
        for (var finding of (entry.findings || []))
            lines.push(qsTr("第 %1 帧：%2；处理：%3；理由：%4").arg(finding.firstFrame).arg(finding.message)
                .arg(finding.status === "ignored" ? qsTr("已忽略") : finding.status === "addressed" ? qsTr("已人工复核") : qsTr("待处理")).arg(finding.reason || ""))
        return lines.join("\n\n")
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
        maximumDimension = Math.min(sequence.width, sequence.height) === 1080 ? Math.max(sequence.width, sequence.height) : 1920
        audioChannels = 2
        videoBitrate = 8000000
        outputProfile = "mp4_h264"
        deliveryPresets = [{id: "", label: qsTr("通用交付；平台规则未选择") }].concat(exporter.deliveryPresets())
        deliveryPresetId = ""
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
        rateNumerator = 30
        rateDenominator = 1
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
                    color: Theme.secondary
                    text: qsTr("导出前会重新核验当前剪辑版本、每个原素材及其完整时间范围。支持 MP4/H.264 + AAC，或 MOV/ProRes 422 HQ、DNxHR HQX + 24 位 PCM；成片经独立完整解码后发布。所有输出为 Rec.709 SDR，母版不恢复原始细节或原生 HDR。")
                }
                Label { text: qsTr("交付与编码"); font.pixelSize: 15; font.weight: Font.DemiBold }
                GridLayout {
                    Layout.fillWidth: true
                    rowSpacing: 8
                    columnSpacing: 14
                    columns: 2
                    Label { text: qsTr("发布准备预设") }
                    ComboBox {
                        objectName: "exportDeliveryPreset"
                        Layout.fillWidth: true
                        model: dialog.deliveryPresets; textRole: "label"
                        enabled: dialog.settingsEditable
                        Accessible.name: qsTr("发布准备预设")
                        onActivated: {
                            dialog.deliveryPresetId = dialog.deliveryPresets[currentIndex].id
                            deliveryRegion.text = dialog.deliveryPresets[currentIndex].region || qsTr("未指定")
                            dialog.updatePlan()
                        }
                    }
                    Label { text: qsTr("交付地区") }
                    TextField { id: deliveryRegion; objectName: "exportDeliveryRegion"; text: qsTr("未指定"); Layout.fillWidth: true
                        enabled: dialog.settingsEditable; maximumLength: 120; Accessible.name: qsTr("交付地区")
                        onTextEdited: dialog.updatePlan() }
                    Label { text: qsTr("交付内容类型") }
                    TextField { id: deliveryContentType; objectName: "exportDeliveryContentType"; text: qsTr("一般短视频"); Layout.fillWidth: true
                        enabled: dialog.settingsEditable; maximumLength: 240; Accessible.name: qsTr("交付内容类型")
                        onTextEdited: dialog.updatePlan() }
                    Label { text: qsTr("交付格式") }
                    ComboBox {
                        objectName: "sequenceExportProfile"
                        Layout.fillWidth: true
                        model: [qsTr("播放文件 · MP4 / H.264 / AAC"), qsTr("专业母版 · MOV / Apple ProRes 422 HQ / PCM"), qsTr("专业母版 · MOV / Avid DNxHR HQX / PCM")]
                        Accessible.name: qsTr("成片交付格式")
                        currentIndex: ["mp4_h264", "prores_422_hq", "dnxhr_hqx"].indexOf(dialog.outputProfile)
                        enabled: dialog.settingsEditable
                        onActivated: function(index) { dialog.outputProfile = ["mp4_h264", "prores_422_hq", "dnxhr_hqx"][index]; dialog.updatePlan() }
                    }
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
                        enabled: dialog.settingsEditable && dialog.outputProfile === "mp4_h264"
                        onActivated: function(index) { dialog.videoBitrate = model[index].value; dialog.updatePlan() }
                    }
                }
                Flow {
                    Layout.fillWidth: true; spacing: 6; enabled: dialog.settingsEditable
                    CheckBox { id: includeSubtitles; objectName: "exportIncludeSubtitles"; text: qsTr("烧录已关联字幕"); checked: true; onToggled: dialog.updatePlan() }
                    CheckBox { id: includeAudio; objectName: "exportIncludeAudio"; text: qsTr("包含声音（关闭则静音）"); checked: true; onToggled: dialog.updatePlan() }
                    CheckBox { id: includeGraphics; objectName: "exportIncludeGraphics"; text: qsTr("包含图卡／文字片头片尾"); checked: true; onToggled: dialog.updatePlan() }
                    CheckBox { id: includeCheckSummary; objectName: "exportIncludeCheckSummary"; text: qsTr("附加检查摘要"); checked: true; onToggled: dialog.updatePlan() }
                }
                ColumnLayout {
                    Layout.fillWidth: true; enabled: dialog.settingsEditable
                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }
                    Label { text: qsTr("交付约定与来源标识"); font.pixelSize: 15; font.weight: Font.DemiBold }
                    CheckBox { id: requiredFileLabel; objectName: "exportRequiredFileLabel"; text: qsTr("交付约定要求文件内来源标识"); onToggled: dialog.updatePlan() }
                    CheckBox { id: requiredVisibleLabel; objectName: "exportRequiredVisibleLabel"; text: qsTr("交付约定要求画面可见提示"); onToggled: dialog.updatePlan() }
                    TextField { id: labelRequirementSource; objectName: "exportLabelRequirementSource"; Layout.fillWidth: true
                        placeholderText: qsTr("交付约定来源 / 版本（必需项须填写）"); Accessible.name: placeholderText; maximumLength: 2000; onTextEdited: dialog.updatePlan() }
                    CheckBox { id: includeFileLabel; objectName: "exportIncludeFileLabel"; text: requiredFileLabel.checked ? qsTr("必需文件内标识将自动写入并回读") : qsTr("可选：写入文件内来源信息")
                        enabled: !requiredFileLabel.checked; onToggled: dialog.updatePlan() }
                    CheckBox { id: includeVisibleLabel; objectName: "exportIncludeVisibleLabel"; text: requiredVisibleLabel.checked ? qsTr("必需可见提示将自动保留") : qsTr("可选：画面添加来源提示")
                        enabled: !requiredVisibleLabel.checked; onToggled: dialog.updatePlan() }
                    ComboBox { id: labelPosition; objectName: "exportLabelPosition"; model: [qsTr("提示放在画面顶部"), qsTr("提示放在画面底部")]; Layout.fillWidth: true
                        Accessible.name: qsTr("可见标识位置"); onActivated: dialog.updatePlan() }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: (dialog.deliveryWorkspace.labels || {}).message || qsTr("适用规则待检查。交付约定不是法律身份认定。") }
                    Repeater { model: (dialog.deliveryWorkspace.labels || {}).rules || []
                        Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText
                            text: modelData.source + " · " + modelData.version + "\n" + modelData.reason }
                    }
                    Repeater { model: (dialog.deliveryWorkspace.labels || {}).credentialLosses || []
                        Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.warning
                            text: modelData.title + "：" + modelData.message }
                    }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; visible: exporter.status === "completed"
                    text: qsTr("可见提示：%1\n文件内来源信息：%2\nC2PA 来源凭证：重新编码不保留源凭证；没有签发新凭证")
                        .arg(exportReport.visibleLabelStatus === "rendered_all_frames" ? qsTr("已写入所有输出帧") : qsTr("未选择添加"))
                        .arg((exportReport.encodedMedia || {}).fileLabelStatus === "read_back_matched" ? qsTr("独立回读匹配") : qsTr("未添加 / 待检查")) }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                    text: qsTr("关闭图卡会隐藏所有图形轨；拍摄在视频里的片头片尾请在独立版本中修剪。关闭检查摘要仍保留来源、授权及输出校验记录。") }
                Label {
                    objectName: "sequenceExportPlan"
                    Layout.fillWidth: true
                    visible: dialog.planReady
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: qsTr("预计输出 %1×%2，%3/%4 fps，%5 帧；%8 / %9；%10 48 kHz、%6 声道、%7 个采样。")
                        .arg(planView.width).arg(planView.height).arg(planView.frameRateNumerator).arg(planView.frameRateDenominator)
                        .arg(planView.frameCount).arg(planView.audioChannels).arg(planView.audioSampleCount)
                        .arg(planView.container).arg(planView.videoCodec).arg(planView.audioCodec)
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
                    color: Theme.warning
                    text: planView.error || ""
                }
                Button {
                    objectName: "prepareSequenceExport"
                    primaryAction: true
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
                    color: exporter.status === "failed" || exporter.status === "stale" ? Theme.warning : Theme.text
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
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                        text: qsTr("交付检查（问题可定位；一般项处理须填理由）。平台规则可能变化，此检查不保证审核通过。文件标识适用性无法判定的项目不能当作已通过。") }
                    Repeater {
                        model: (exportReport.deliveryReview || {}).findings || []
                        delegate: ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                text: modelData.message + " · " + modelData.status + (modelData.reason ? " · " + modelData.reason : "") }
                            TextField { id: findingReason; Layout.fillWidth: true; visible: modelData.canIgnore
                                placeholderText: qsTr("处理理由（必填）"); Accessible.name: qsTr("交付问题处理理由")
                                maximumLength: 2000 }
                            Flow { Layout.fillWidth: true; spacing: 6
                                Button { text: qsTr("定位至第 %1 帧").arg(modelData.firstFrame); Accessible.name: text
                                    onClicked: dialog.locateDeliveryFinding(dialog.baseline, modelData.firstFrame, modelData.objectId || "") }
                                Button { text: qsTr("忽略并保留理由"); visible: modelData.canIgnore; enabled: findingReason.text.trim().length > 0
                                    onClicked: exporter.reviewDeliveryFinding(modelData.id, "ignored", findingReason.text) }
                                Button { text: qsTr("已人工复核"); visible: modelData.canIgnore; enabled: findingReason.text.trim().length > 0
                                    onClicked: exporter.reviewDeliveryFinding(modelData.id, "addressed", findingReason.text) }
                            }
                        }
                    }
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
                            color: modelData.requiresConfirmation ? Theme.warning : Theme.text
                            text: qsTr("%1 · %2\n%3")
                                .arg(modelData.sourceName).arg(modelData.statusLabel).arg(modelData.description || "")
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: Boolean(compatibility.requiresConfirmation)
                        wrapMode: Text.Wrap
                        color: Theme.warning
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
                        delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.warning; text: "• " + modelData }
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
                        text: dialog.outputProfile === "mp4_h264" ? qsTr("选择新 MP4 文件并开始导出…") : qsTr("选择新 MOV 母版并开始导出…")
                        Accessible.name: text
                        onClicked: outputDialog.open()
                    }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: exporter.canExportAudio
                        text: qsTr("也可将完整时间线的轨道混音导出为 48 kHz PCM WAV（16 位、版本声道数）；此操作不经过 MP4/AAC 压缩，并附加来源与授权登记摘要。") }
                    Button { objectName: "chooseSequenceAudioExportDestination"; visible: exporter.canExportAudio
                        enabled: exporter.canExportAudio; text: qsTr("导出完整混音为 PCM WAV…"); Accessible.name: text
                        onClicked: audioOutputDialog.open() }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                        text: qsTr("独立字幕按当前剪辑时间位置输出。SRT/VTT 纯文本不保留画面字体、样式、动画与说话人元数据；可与烧录字幕分别交付。") }
                    RowLayout {
                        Button { text: qsTr("导出剪辑字幕 SRT…"); onClicked: { subtitleOutput.format = "srt"; subtitleOutput.open() } }
                        Button { text: qsTr("导出剪辑字幕 VTT…"); onClicked: { subtitleOutput.format = "vtt"; subtitleOutput.open() } }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: (dialog.deliveryWorkspace.history || []).length > 0
                    text: qsTr("历史依据：%1。更换地区、平台、内容类型、规格或来源后需重新检查；旧记录保留。最多显示最近 100 条。")
                        .arg(dialog.deliveryWorkspace.current ? qsTr("与当前一致") : qsTr("待复核"))
                }
                Repeater {
                    model: dialog.deliveryWorkspace.history || []
                    delegate: Button {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.recordedAt + " · " + (modelData.current ? qsTr("当前依据") : qsTr("待复核／旧依据"))
                        onClicked: { historyDetail.text = dialog.historyText(modelData); historyDialog.open() }
                    }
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
        title: qsTr("选择新成片路径")
        fileMode: FileDialog.SaveFile
        nameFilters: dialog.outputProfile === "mp4_h264" ? [qsTr("MP4 成片 (*.mp4)")] : [qsTr("MOV 专业母版 (*.mov)")]
        onAccepted: dialog.exporter.exportTo(selectedFile)
    }
    Dialog {
        id: historyDialog; title: qsTr("交付检查旧依据与结论"); modal: true; focus: true
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(760, parent.width - 40); height: Math.min(620, parent.height - 40)
        standardButtons: Dialog.Close
        contentItem: ScrollView { TextArea { id: historyDetail; readOnly: true; wrapMode: TextEdit.Wrap
            Accessible.name: qsTr("交付检查旧依据与结论"); selectByMouse: true } }
    }
    FileDialog { id: audioOutputDialog; objectName: "sequenceAudioExportFileDialog"
        title: qsTr("选择新 PCM WAV 混音输出路径"); fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("PCM WAV (*.wav)")]
        onAccepted: dialog.exporter.exportAudioTo(selectedFile)
    }
    FileDialog { id: subtitleOutput; property string format: "srt"; title: qsTr("导出剪辑纯文本字幕"); fileMode: FileDialog.SaveFile
        nameFilters: format === "srt" ? ["SRT (*.srt)"] : ["WebVTT (*.vtt)"]
        onAccepted: dialog.exporter.exportSubtitlesTo(selectedFile, format) }
}
