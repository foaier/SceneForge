import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "mediaProcessingDialog"
    required property var processor
    property var sourceFiles: []
    property var replacementAudioFiles: []
    property string outputDirectory: ""
    property string outputFile: ""
    property bool reviewed: false
    property string preparationError: ""
    title: qsTr("独立媒体处理")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(900, parent.width - 32); height: Math.min(760, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function localPath(url) { return processor.localPath(url) }
    function invalidate() {
        preparationError = ""
        if (processor && !processor.busy) processor.reset()
    }
    onSourceFilesChanged: invalidate()
    onReplacementAudioFilesChanged: invalidate()
    onOutputDirectoryChanged: invalidate()
    onOutputFileChanged: invalidate()
    function selectedSources() { return sourceFiles.map(function(url) { return {path: localPath(url), rightsStatus: "unknown",
        audioPath: replacementAudioFiles.length ? localPath(replacementAudioFiles[0]) : "", audioRightsStatus: "unknown"} }) }
    function prepareOptions() {
        var operation = operationChoice.currentIndex === 0 ? "convert" : operationChoice.currentIndex === 1 ? "concat"
            : operationChoice.currentIndex === 2 ? "mixAudio" : "replaceAudio"
        var targetDirectory = operation === "convert" ? outputDirectory : localPath(outputFile).replace(/[\\/][^\\/]*$/, "")
        var result = {operation: operation, outputDirectory: targetDirectory,
            format: operation === "convert" ? formatChoice.currentText : localPath(outputFile).split(".").pop()}
        if (operation === "convert") {
            result.maximumDimension = maximumDimension.value; result.cropWidth = cropWidth.value; result.cropHeight = cropHeight.value
            result.cropX = cropX.value; result.cropY = cropY.value
            result.orientation = orientationChoice.currentIndex * 90; result.videoBitrate = bitrate.value
            result.frameRate = frameRateChoice.currentValue; result.channels = channelChoice.currentIndex
        }
        if (operation !== "convert") result.destination = localPath(outputFile)
        return result
    }
    function showProcessor() { processor.reset(); sourceFiles = []; replacementAudioFiles = []; outputDirectory = ""; outputFile = ""; reviewed = false; open() }
    onClosed: if (processor.busy) processor.cancel(); else processor.reset()
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ScrollView {
      id: scroller
      clip: true
      contentWidth: availableWidth
      ColumnLayout {
        width: scroller.availableWidth
        spacing: 10
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap
            text: qsTr("独立媒体处理在新文件中执行，不改作品时间线或原件。每项先写入独占暂存文件，再完整复核并发布；失败项不会清理其他已完成结果。") }
        RowLayout {
            Layout.fillWidth: true
            Button { objectName: "chooseMediaProcessingSources"; enabled: !processor.busy; text: qsTr("选择输入媒体…"); onClicked: sourceDialog.open() }
            Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: qsTr("已选 %1 项").arg(sourceFiles.length) }
        }
        ComboBox { id: operationChoice; objectName: "mediaProcessingOperation"; Layout.fillWidth: true
            enabled: !processor.busy; onCurrentIndexChanged: invalidate()
            model: [qsTr("格式转换／批量处理"), qsTr("拼接视频"), qsTr("合并声音"), qsTr("替换音轨")]
            Accessible.name: qsTr("媒体处理操作") }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: operationChoice.currentIndex === 0
            text: qsTr("转换默认保留源帧率与声道；换帧率使用重复／抽取帧，混成单声道可能抵消反相信号。缩放不放大较小画面，按比例缩至偶数尺寸；裁切后旋转。WebM 使用 VP9/Opus，其余视频使用 H.264/AAC，均可能损失细节；WAV 仅输出 16 位 PCM 声音。") }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: operationChoice.currentIndex !== 0
            text: operationChoice.currentIndex === 1 ? qsTr("拼接采用视频流复制，输出沿用首段参数；输入编码、画面尺寸、帧率和音轨需兼容，不兼容时该操作失败且不会发布输出。")
                : operationChoice.currentIndex === 2 ? qsTr("合声输出 WAV 为 PCM，M4A 为 AAC；原输入不变，合声结果长度取最长输入。")
                    : qsTr("换轨保留视频编码、尺寸和帧率，输出 AAC 声音；短声音补静音，超出画面时长的声音会截断。") }
        RowLayout { Layout.fillWidth: true; visible: operationChoice.currentIndex === 0; enabled: !processor.busy
            Label { text: qsTr("输出格式") }
            ComboBox { id: formatChoice; objectName: "mediaProcessingFormat"; model: ["mp4", "mov", "mkv", "webm", "wav"]; Accessible.name: qsTr("输出格式"); onCurrentIndexChanged: invalidate() }
            Label { text: qsTr("长边") }
            SpinBox { id: maximumDimension; objectName: "mediaProcessingDimension"; from: 0; to: 8192; value: 0; editable: true; Accessible.name: qsTr("输出长边"); onValueChanged: invalidate() }
            Label { text: qsTr("码率") }
            SpinBox { id: bitrate; objectName: "mediaProcessingBitrate"; from: 0; to: 100000000; stepSize: 1000000; value: 8000000; editable: true; Accessible.name: qsTr("视频码率"); onValueChanged: invalidate() }
        }
        RowLayout { Layout.fillWidth: true; visible: operationChoice.currentIndex === 0; enabled: !processor.busy
            Label { text: qsTr("帧率") }
            ComboBox { id: frameRateChoice; objectName: "mediaProcessingFrameRate"; textRole: "label"; valueRole: "value"
                model: [{label: qsTr("沿用来源"), value: "source"}, {label: "23.976", value: "24000/1001"},
                    {label: "24", value: "24"}, {label: "25", value: "25"}, {label: "29.97", value: "30000/1001"},
                    {label: "30", value: "30"}, {label: "50", value: "50"}, {label: "59.94", value: "60000/1001"}, {label: "60", value: "60"}]
                Accessible.name: qsTr("输出帧率"); onCurrentIndexChanged: invalidate() }
            Label { text: qsTr("声道") }
            ComboBox { id: channelChoice; objectName: "mediaProcessingChannels"; model: [qsTr("沿用来源"), qsTr("单声道"), qsTr("双声道")]
                Accessible.name: qsTr("输出声道"); onCurrentIndexChanged: invalidate() }
        }
        GridLayout { columns: 4; Layout.fillWidth: true; visible: operationChoice.currentIndex === 0; enabled: !processor.busy
            Label { text: qsTr("裁切宽×高") }
            SpinBox { id: cropWidth; objectName: "mediaProcessingCropWidth"; from: 0; to: 8192; editable: true; Accessible.name: qsTr("裁切宽度"); onValueChanged: invalidate() }
            Label { text: qsTr("裁切高度") }
            SpinBox { id: cropHeight; objectName: "mediaProcessingCropHeight"; from: 0; to: 8192; editable: true; Accessible.name: qsTr("裁切高度"); onValueChanged: invalidate() }
            Label { text: qsTr("位置 X/Y") }
            SpinBox { id: cropX; objectName: "mediaProcessingCropX"; from: 0; to: 8192; editable: true; Accessible.name: qsTr("裁切横坐标"); onValueChanged: invalidate() }
            Label { text: qsTr("裁切纵坐标") }
            SpinBox { id: cropY; objectName: "mediaProcessingCropY"; from: 0; to: 8192; editable: true; Accessible.name: qsTr("裁切纵坐标"); onValueChanged: invalidate() }
            Label { text: qsTr("方向") }
            ComboBox { id: orientationChoice; objectName: "mediaProcessingOrientation"; model: ["0°", "90°", "180°", "270°"]; Accessible.name: qsTr("输出方向"); onCurrentIndexChanged: invalidate() }
        }
        RowLayout { Layout.fillWidth: true; enabled: !processor.busy
            Button { objectName: "chooseMediaProcessingOutput"; text: operationChoice.currentIndex === 0 ? qsTr("选择输出目录…") : qsTr("选择输出文件…"); onClicked: operationChoice.currentIndex === 0 ? outputFolder.open() : outputFileDialog.open() }
            Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: operationChoice.currentIndex === 0 ? outputDirectory : outputFile }
        }
        RowLayout { Layout.fillWidth: true; visible: operationChoice.currentIndex === 3; enabled: !processor.busy
            Button { objectName: "chooseReplacementAudio"; text: qsTr("选择替换声音…"); onClicked: replacementAudioDialog.open() }
            Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: replacementAudioFiles.length ? localPath(replacementAudioFiles[0]) : qsTr("尚未选择替换声音") }
        }
        Button { objectName: "prepareMediaProcessing"; text: qsTr("检查处理范围"); enabled: !processor.busy && sourceFiles.length > 0
            && (operationChoice.currentIndex === 0 ? outputDirectory.length > 0 : outputFile.length > 0)
            && (operationChoice.currentIndex !== 3 || replacementAudioFiles.length === 1)
            && (operationChoice.currentIndex !== 1 && operationChoice.currentIndex !== 2 || sourceFiles.length > 1)
            && (operationChoice.currentIndex !== 3 || sourceFiles.length === 1); onClicked: { reviewed = false; var result = processor.prepare(selectedSources(), prepareOptions()); preparationError = result.ok ? "" : result.error } }
        Label { objectName: "mediaProcessingMessage"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: preparationError || processor.status === "failed" || processor.status === "partial" ? "#FFB4A9" : "#ECEDEF"; text: preparationError || processor.message || "" }
        Repeater { model: processor.rows || []; delegate: RowLayout {
            required property var modelData; Layout.fillWidth: true
            Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; text: qsTr("第 %1 项 · %2\n%3\n%4").arg(modelData.index + 1)
                .arg(({pending: qsTr("待处理"), completed: qsTr("已完成"), failed: qsTr("失败"), cancelled: qsTr("已取消"), not_started: qsTr("未开始")})[modelData.state] || modelData.state)
                .arg(modelData.source).arg(modelData.message || modelData.output || modelData.destination || "") }
            Button { text: qsTr("取消此项"); visible: processor.busy && operationChoice.currentIndex === 0; onClicked: processor.cancelItem(modelData.index) }
        } }
        CheckBox { id: acknowledgement; objectName: "acknowledgeMediaProcessing"; visible: processor.prepared; enabled: !processor.busy; checked: processor.acknowledged; text: qsTr("我已查看输出规格、质量影响和来源授权登记"); onClicked: processor.acknowledged = checked }
        Button { objectName: "startMediaProcessing"; text: qsTr("开始处理"); enabled: processor.prepared && processor.acknowledged && !processor.busy; onClicked: processor.start() }
        Button { objectName: "retryMediaProcessing"; text: qsTr("重新检查未完成项"); visible: !processor.busy && ["partial", "failed", "cancelled"].indexOf(processor.status) >= 0; onClicked: processor.retryIncomplete() }
        ProgressBar { objectName: "mediaProcessingProgress"; Layout.fillWidth: true; visible: processor.busy || processor.status === "completed"; from: 0; to: 100; value: processor.progress; Accessible.name: qsTr("媒体处理进度") }
    }
    }
    footer: DialogButtonBox {
        Button { objectName: "cancelMediaProcessing"; visible: processor.busy; text: qsTr("取消"); onClicked: processor.cancel() }
        Button { objectName: "closeMediaProcessing"; text: qsTr("关闭"); onClicked: dialog.close() }
    }
    FileDialog { id: sourceDialog; objectName: "mediaProcessingSourceDialog"; title: qsTr("选择输入媒体"); fileMode: FileDialog.OpenFiles; onAccepted: dialog.sourceFiles = selectedFiles }
    FileDialog { id: replacementAudioDialog; objectName: "replacementAudioDialog"; title: qsTr("选择替换声音"); fileMode: FileDialog.OpenFile; onAccepted: dialog.replacementAudioFiles = [selectedFile] }
    FolderDialog { id: outputFolder; objectName: "mediaProcessingOutputFolder"; title: qsTr("选择输出目录"); onAccepted: dialog.outputDirectory = localPath(selectedFolder) }
    FileDialog { id: outputFileDialog; objectName: "mediaProcessingOutputFile"; title: qsTr("选择新输出文件"); fileMode: FileDialog.SaveFile
        nameFilters: operationChoice.currentIndex === 1 ? [qsTr("视频 (*.mp4 *.mov *.mkv *.webm)")]
            : operationChoice.currentIndex === 2 ? [qsTr("声音 (*.wav *.m4a)")] : [qsTr("视频 (*.mp4 *.mov *.mkv)")]
        onAccepted: dialog.outputFile = localPath(selectedFile) }
}
