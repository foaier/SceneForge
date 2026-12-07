import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs as NativeDialogs
import "SpeechPlanSummary.js" as SpeechPlanSummary

Dialog {
    id: dialog
    objectName: "dialogueAudioDialog"
    required property var projects
    property bool soundMode: false
    required property var audio
    property string lineId: ""
    property var baseline: ({})
    property var selected: ({})
    property var candidates: baseline.candidates || []
    property bool dirty: false
    property string localError: ""
    property url recordingFile: ""
    signal inspectMedia(string lineId, string candidateId)
    signal generateSpeech(string lineId)
    signal selectRoleVoice(string lineId, string candidateId)
    signal editSpeechPlan(string lineId)
    readonly property var rights: [
        { label: qsTr("待确认"), value: "unknown" }, { label: qsTr("正在确认"), value: "pending" },
        { label: qsTr("已获授权"), value: "authorized" }, { label: qsTr("有限制"), value: "restricted" },
        { label: qsTr("不可使用"), value: "unusable" }]
    title: soundMode ? qsTr("音乐与音效候选") : qsTr("对白录音与候选")
    modal: true; focus: true
    parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(880, parent.width - 32); height: Math.min(780, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }

    function showLine(id) {
        lineId = id; dirty = false; localError = ""; recordingFile = ""
        importTitle.text = ""; importSource.text = ""; importEvidence.text = ""; importRights.currentIndex = 0
        reload(""); open()
    }
    function reload(candidateId) {
        baseline = soundMode ? projects.soundCueSnapshot(lineId) : projects.dialogueAudioSnapshot(lineId)
        var index = candidates.findIndex(item => item.id === candidateId)
        choice.currentIndex = index >= 0 ? index : candidates.length ? 0 : -1
        loadSelected()
    }
    function loadSelected() {
        selected = choice.currentIndex >= 0 ? candidates[choice.currentIndex] : ({})
        candidateTitle.text = selected.title || ""; candidateSource.text = selected.sourceDescription || ""
        candidateEvidence.text = selected.rightsEvidence || ""
        candidateRights.currentIndex = Math.max(0, rights.findIndex(item => item.value === selected.rightsStatus))
        start.text = String(selected.clipStartSeconds || 0); end.text = String(selected.clipEndSeconds || 0)
        position.text = String((selected.placementMilliseconds || 0) / 1000)
        mixGain.text = String(selected.mixSettings ? selected.mixSettings.gain : 1)
        mixMuted.checked = !!(selected.mixSettings && selected.mixSettings.muted)
        var shots = [{ id: "", label: qsTr("暂不关联镜头") }]
        for (var item of projects.shots) shots.push({ id: item.id, label: item.title || item.id })
        if (selected.shotId && !shots.some(item => item.id === selected.shotId))
            shots.push({ id: selected.shotId, label: qsTr("原镜头已移除（可重新选择）") })
        shot.model = shots; shot.currentIndex = Math.max(0, shots.findIndex(item => item.id === (selected.shotId || "")))
        dirty = false
    }
    function save(status) {
        var fields = { title: candidateTitle.text, sourceDescription: candidateSource.text,
            rightsStatus: rights[candidateRights.currentIndex].value, rightsEvidence: candidateEvidence.text,
            clipStartSeconds: start.text.trim() ? Number(start.text) : NaN,
            clipEndSeconds: end.text.trim() ? Number(end.text) : NaN,
            placementSeconds: position.text.trim() ? Number(position.text) : NaN,
            status: status || selected.status }
        // 已删除的镜头保留为可见的历史关联；只有实际改选时才修改身份。
        if (shot.model[shot.currentIndex].id !== selected.shotId) fields.shotId = shot.model[shot.currentIndex].id
        if (soundMode) {
            fields.firstFrame = Math.round(fields.clipStartSeconds * selected.format.sampleRate)
            fields.endFrame = Math.round(fields.clipEndSeconds * selected.format.sampleRate)
            delete fields.clipStartSeconds; delete fields.clipEndSeconds; delete fields.placementSeconds; delete fields.shotId
        } else {
            fields.mixSettings = { gain: mixGain.text.trim() ? Number(mixGain.text) : NaN, muted: mixMuted.checked }
        }
        var success = soundMode ? projects.editSoundCandidate(baseline, selected.id, fields) : projects.editDialogueAudio(baseline, selected.id, fields)
        if (!success) { localError = projects.errorMessage; return }
        var id = selected.id; dirty = false; localError = ""; reload(id)
    }
    function importFile() {
        if (dirty) { localError = qsTr("请先保存候选修改，或放弃修改并刷新。"); return }
        localError = ""
        audio.importRecording(lineId, recordingFile, importTitle.text, importSource.text,
                              rights[importRights.currentIndex].value, importEvidence.text)
    }
    onClosed: audio.cancel()
    AudioSignalCheckDialog { id: signalCheck; checker: audioSignalCheckController; audio: dialog.audio }
    Connections {
        target: dialog.audio
        function onChanged() {
            if (dialog.visible && !dialog.dirty && dialog.audio.status === "completed") dialog.reload(dialog.selected.id || "")
        }
    }
    NativeDialogs.FileDialog {
        id: filePicker; title: qsTr("选择声音文件"); nameFilters: [qsTr("声音文件 (*.wav *.mp3 *.m4a *.aac)")]
        onAccepted: dialog.recordingFile = selectedFile
    }
    Dialog {
        id: removal; objectName: dialog.soundMode ? "removeSoundAudioConfirmation" : "removeDialogueAudioConfirmation"
        title: qsTr("移除此候选？"); modal: true; parent: Overlay.overlay; anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label { width: 350; wrapMode: Text.Wrap; text: qsTr("移除此候选记录，作品内的声音原件仍保留。") }
        onAccepted: {
            if (!(dialog.soundMode ? dialog.projects.removeSoundCandidate(dialog.baseline, dialog.selected.id) : dialog.projects.removeDialogueAudio(dialog.baseline, dialog.selected.id))) dialog.localError = dialog.projects.errorMessage
            else { dialog.dirty = false; dialog.reload("") }
        }
    }
    contentItem: ColumnLayout {
        Label { Layout.fillWidth: true; text: dialog.soundMode ? (dialog.baseline.cue || {}).title || "" : (dialog.baseline.line || {}).text || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight }
        ScrollView {
            id: scroll; objectName: "dialogueAudioScroll"; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Button { objectName: "openNativeSpeech"; visible: !dialog.soundMode; text: qsTr("本机生成对白…"); enabled: !dialog.audio.busy && !dialog.dirty; onClicked: dialog.generateSpeech(dialog.lineId) }
                Button { objectName: "openSpeechPlan"; visible: !dialog.soundMode; text: qsTr("本句朗读控制…"); enabled: !dialog.audio.busy && !dialog.dirty; onClicked: dialog.editSpeechPlan(dialog.lineId) }
                GroupBox {
                    title: dialog.soundMode ? qsTr("导入音乐、环境声或音效") : qsTr("导入真人录音"); Layout.fillWidth: true; enabled: !dialog.audio.busy
                    ColumnLayout {
                        anchors.fill: parent
                        RowLayout {
                            Button { objectName: "chooseDialogueRecording"; text: qsTr("选择音频…"); onClicked: filePicker.open() }
                            Label { Layout.fillWidth: true; text: String(dialog.recordingFile) || qsTr("尚未选择文件"); elide: Text.ElideMiddle; textFormat: Text.PlainText }
                        }
                        TextField { id: importTitle; objectName: "recordingTitle"; Layout.fillWidth: true; placeholderText: qsTr("录音名称"); Accessible.name: placeholderText; maximumLength: 200 }
                        TextField { id: importSource; objectName: "recordingSource"; Layout.fillWidth: true; placeholderText: qsTr("来源，例如本人录音、配音演员交付"); Accessible.name: qsTr("录音来源"); maximumLength: 4000 }
                        RowLayout {
                            ComboBox { id: importRights; objectName: "recordingRights"; model: dialog.rights; textRole: "label"; Accessible.name: qsTr("导入录音授权状态") }
                            TextField { id: importEvidence; objectName: "recordingEvidence"; Layout.fillWidth: true; placeholderText: qsTr("授权依据与限制，已授权时必填"); Accessible.name: qsTr("导入录音授权依据"); maximumLength: 4000 }
                            Button { objectName: "importDialogueRecording"; text: qsTr("导入为候选"); onClicked: dialog.importFile() }
                        }
                        Label { Layout.fillWidth: true; text: qsTr("支持 WAV（8／16／24／32 位整数、32 位浮点）、MP3 和 AAC/M4A，单／双声道、8–96 kHz。原文件与解码后的音频均不超过 512 MiB。高位深原件和混音精度保留，设备试听转换为 16 位，限幅会提示。长录音可随时停止，混合试听另有范围限制。"); wrapMode: Text.Wrap; color: "#A5A8AE" }
                    }
                }
                ComboBox {
                    id: choice; objectName: "dialogueAudioChoice"; Layout.fillWidth: true; model: dialog.candidates; textRole: "title"
                    Accessible.name: qsTr("录音候选"); enabled: !dialog.audio.busy && !dialog.dirty
                    onActivated: dialog.loadSelected()
                }
                Label { visible: !dialog.candidates.length; text: qsTr("尚无录音候选，导入后可在这里比较、调整和采用。"); wrapMode: Text.Wrap; Layout.fillWidth: true }
                ColumnLayout {
                    visible: !!dialog.selected.id; enabled: !dialog.audio.busy; Layout.fillWidth: true
                    Label {
                        objectName: "speechGenerationOrigin"; visible: !!dialog.selected.generation; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: dialog.selected.generation ? qsTr("生成来源：Windows 系统声音 %1（%2）\n语速 %3 · %4\n执行普通文字、语速及下方记录的朗读控制（若有）；自由文字备注未自动执行。该记录不会随来源说明编辑而改变。")
                            .arg(dialog.selected.generation.voiceName).arg(dialog.selected.generation.voiceLanguage)
                            .arg(dialog.selected.generation.rate).arg(dialog.selected.generation.generatedAt) : ""
                    }
                    Label { objectName: "speechPlanOrigin"; visible: !!(dialog.selected.generation || {}).speechPlan; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: SpeechPlanSummary.summary((dialog.selected.generation || {}).speechPlan) }
                    Button {
                        objectName: "selectCandidateRoleVoice"; text: qsTr("将此声音用于角色…"); Accessible.name: text
                        visible: !dialog.soundMode && !!dialog.selected.generation && (dialog.baseline.line || {}).speakerKind === "character"
                        enabled: !dialog.dirty && !dialog.audio.busy && !dialog.selected.fileMissing && dialog.selected.rightsStatus !== "unusable"
                        onClicked: dialog.selectRoleVoice(dialog.lineId, dialog.selected.id)
                    }
                    Label {
                        objectName: "candidateRoleVoiceComparison"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"
                        visible: !dialog.soundMode && !!dialog.selected.id && dialog.selected.voiceSelectionStatus !== "none"
                        text: dialog.selected.voiceSelectionStatus === "different" ? qsTr("实际生成声音或语速与角色当前选择不同，可能是单次调整，请试听核对。")
                            : dialog.selected.voiceSelectionStatus === "unknown" ? qsTr("此录音没有可比较的生成声音身份，是否符合角色选择需人工试听。")
                            : qsTr("生成声音身份与语速符合角色当前选择；情绪、发音和听感仍需试听。")
                    }
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"
                        text: (dialog.selected.status === "accepted" ? qsTr("已采用") : dialog.selected.status === "rejected" ? qsTr("已拒绝") : qsTr("备选"))
                            + (dialog.selected.stale ? qsTr(" · 创作要求或来源已变化，需复核") : "")
                            + (dialog.selected.positionUnresolved ? qsTr(" · 位置待重新确认，请核对镜头和开始位置后保存") : "")
                            + (dialog.selected.fileMissing ? qsTr(" · 录音原件缺失") : "") + (dialog.selected.shotMissing ? qsTr(" · 原镜头已移除") : "")
                    }
                    Label {
                        objectName: "recordingFormatInfo"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#A5A8AE"
                        text: dialog.selected.id ? qsTr("原录音 %1 秒 · %2 Hz · %3 声道 · %4 位%5").arg(dialog.selected.format.frameCount / dialog.selected.format.sampleRate)
                            .arg(dialog.selected.format.sampleRate).arg(dialog.selected.format.channels).arg(dialog.selected.format.bitsPerSample)
                            .arg(dialog.selected.format.encoding === "float" ? qsTr("浮点") : qsTr("整数"))
                            + (dialog.selected.format.validBitsPerSample ? qsTr(" · 有效 %1 位").arg(dialog.selected.format.validBitsPerSample) : "") : ""
                    }
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        visible: !dialog.soundMode && !!dialog.selected.stale
                        text: !dialog.soundMode && dialog.selected.id ? qsTr("导入时的台词（%1）：%2").arg(dialog.selected.inputSnapshot.language).arg(dialog.selected.inputSnapshot.text) : ""
                    }
                    TextField { id: candidateTitle; objectName: "audioCandidateTitle"; Layout.fillWidth: true; Accessible.name: qsTr("候选名称"); maximumLength: 200; onTextEdited: dialog.dirty = true }
                    TextField { id: candidateSource; objectName: "audioCandidateSource"; Layout.fillWidth: true; Accessible.name: qsTr("候选来源"); maximumLength: 4000; onTextEdited: dialog.dirty = true }
                    RowLayout {
                        ComboBox { id: candidateRights; objectName: "audioCandidateRights"; model: dialog.rights; textRole: "label"; Accessible.name: qsTr("候选授权状态"); onActivated: dialog.dirty = true }
                        TextField { id: candidateEvidence; objectName: "audioCandidateEvidence"; Layout.fillWidth: true; Accessible.name: qsTr("候选授权依据"); placeholderText: Accessible.name; maximumLength: 4000; onTextEdited: dialog.dirty = true }
                    }
                    GridLayout {
                        columns: 2; Layout.fillWidth: true
                        Label { text: qsTr("录音片段起点（秒）") }
                        TextField { id: start; objectName: "audioClipStart"; Layout.fillWidth: true; Accessible.name: qsTr("录音片段起点秒"); onTextEdited: dialog.dirty = true }
                        Label { text: qsTr("录音片段终点（秒）") }
                        TextField { id: end; objectName: "audioClipEnd"; Layout.fillWidth: true; Accessible.name: qsTr("录音片段终点秒"); onTextEdited: dialog.dirty = true }
                        Label { visible: !dialog.soundMode; text: qsTr("目标镜头") }
                        ComboBox { id: shot; visible: !dialog.soundMode; objectName: "audioShot"; Layout.fillWidth: true; textRole: "label"; Accessible.name: qsTr("录音目标镜头"); onActivated: dialog.dirty = true }
                        Label { visible: !dialog.soundMode; text: qsTr("画面开始位置（秒）") }
                        TextField { id: position; visible: !dialog.soundMode; objectName: "audioPlacement"; Layout.fillWidth: true; Accessible.name: qsTr("画面开始位置秒"); onTextEdited: dialog.dirty = true }
                        Label { visible: !dialog.soundMode; text: qsTr("混音音量（0–4 倍）") }
                        TextField { id: mixGain; visible: !dialog.soundMode; objectName: "dialogueMixGain"; Layout.fillWidth: true; Accessible.name: qsTr("对白混音音量倍数"); onTextEdited: dialog.dirty = true }
                    }
                    CheckBox { id: mixMuted; visible: !dialog.soundMode; objectName: "dialogueMixMuted"; text: qsTr("在混音中静音此候选"); Accessible.name: text; onToggled: dialog.dirty = true }
                    Label { visible: !dialog.soundMode; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("音量和静音用于混合试听及混音画面预览，采用此候选后生效。下方候选试听、逐句画面对照和信号检查保持原声；原录音不变。静音或音量为零时不触发其他声音的对白避让。") }
                    Label { visible: !dialog.soundMode; Layout.fillWidth: true; text: qsTr("选择镜头时，位置相对于该镜头；未选择时相对于本集。试听按钮播放声音；若需同时查看画面，请先在“画面与字幕时间对照”中检查并保存关联，再进入共同预览。"); wrapMode: Text.Wrap; color: "#A5A8AE" }
                    Flow {
                        Layout.fillWidth: true; spacing: 6
                        Button { objectName: "saveDialogueAudio"; text: qsTr("保存调整"); onClicked: dialog.save("") }
                        Button { objectName: "acceptDialogueAudio"; text: qsTr("采用此候选"); onClicked: dialog.save("accepted") }
                        Button { objectName: "rejectDialogueAudio"; text: qsTr("拒绝"); onClicked: dialog.save("rejected") }
                        Button { objectName: "restoreDialogueAudio"; text: qsTr("恢复为备选"); onClicked: dialog.save("candidate") }
                        Button { objectName: "removeDialogueAudio"; text: qsTr("移除记录…"); enabled: !dialog.dirty; onClicked: removal.open() }
                    }
                    Flow {
                        Layout.fillWidth: true; spacing: 6; enabled: !dialog.dirty
                        Button { objectName: "previewDialogueAudio"; text: qsTr("试听已保存片段"); onClicked: dialog.audio.preview(dialog.lineId, dialog.selected.id) }
                        Button { objectName: "previewWholeDialogueAudio"; text: qsTr("试听整段录音"); onClicked: dialog.soundMode ? dialog.audio.preview(dialog.lineId, dialog.selected.id, true) : dialog.audio.previewWhole(dialog.lineId, dialog.selected.id) }
                        Button { objectName: "openAudioSignalCheck"; text: qsTr("检查声音片段…"); enabled: !dialog.audio.busy && !audioSignalCheckController.busy; onClicked: signalCheck.showCheck(dialog.soundMode ? "sound" : "dialogue", dialog.lineId, dialog.selected.id) }
                        Button { objectName: "previewDialogueSequence"; visible: !dialog.soundMode; text: qsTr("顺序试听本集同语言对白"); onClicked: dialog.audio.previewSequence(dialog.baseline.line.language) }
                        Button { objectName: "openDialogueMediaCheck"; visible: !dialog.soundMode; enabled: !dialog.audio.busy; text: qsTr("画面与字幕时间对照…"); onClicked: dialog.inspectMedia(dialog.lineId, dialog.selected.id) }
                    }
                }
            }
        }
        Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.localError || dialog.audio.message; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: dialog.localError || dialog.audio.status === "failed" ? "#EF9A9A" : "#A5A8AE"; Accessible.name: text }
        RowLayout {
            Button { objectName: "refreshDialogueAudio"; text: dialog.dirty ? qsTr("放弃修改并刷新") : qsTr("刷新"); enabled: !dialog.audio.busy; onClicked: { dialog.dirty = false; dialog.localError = ""; dialog.reload(dialog.selected.id || "") } }
            Button { objectName: "stopDialogueAudio"; text: qsTr("停止／取消"); enabled: dialog.audio.busy; onClicked: dialog.audio.cancel() }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
}
