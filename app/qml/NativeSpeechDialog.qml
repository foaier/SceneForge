import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "SpeechPlanSummary.js" as SpeechPlanSummary

Dialog {
    id: dialog
    objectName: settingsMode ? "nativeSpeechSettingsDialog" : "nativeSpeechDialog"
    required property var speech
    property bool settingsMode: false
    property bool loadingVoices: false
    property var preferred: ({})
    property var input: (speech.request || {}).input || ({})
    readonly property bool planStale: !!input.speechPlan && (input.speechPlan.sourceText !== input.text || input.speechPlan.sourceLanguage.toLowerCase() !== String(input.language || "").toLowerCase())
    property var voice: voiceChoice.currentIndex >= 0 ? speech.voices[voiceChoice.currentIndex] || ({}) : ({})
    title: settingsMode ? qsTr("本机语音设置") : qsTr("生成对白试听")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(760, parent.width - 32); height: Math.min(750, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function refresh() {
        if (speech.refreshVoices()) loadingVoices = true
    }
    function showLine(lineId) {
        if (!speech.prepare(lineId)) return
        settingsMode = false; acknowledged.checked = false; candidateTitle.text = qsTr("本机语音候选")
        rate.value = speech.defaultRate; open(); refresh()
    }
    function showSettings() {
        if (speech.busy) return
        settingsMode = true; rate.value = speech.defaultRate; open(); refresh()
    }
    function demands(map) {
        var labels = { tone: qsTr("语气"), emotion: qsTr("情绪"), pace: qsTr("语速描述"), pauses: qsTr("停顿"),
            emphasis: qsTr("强调"), pronunciation: qsTr("发音"), traits: qsTr("音色"), pitch: qsTr("音高"),
            expression: qsTr("表达方式"), emotionRange: qsTr("情绪范围"), dialogueExample: qsTr("对白示例") }
        var parts = []
        for (var key in map) if (String(map[key]).trim()) parts.push((labels[key] || key) + "：" + map[key])
        return parts.length ? parts.join("\n") : qsTr("未填写")
    }
    onClosed: speech.discard()
    Connections {
        target: dialog.speech
        function onChanged() {
            if (dialog.loadingVoices && !dialog.speech.busy) {
                dialog.loadingVoices = false
                dialog.preferred = dialog.speech.preferredVoice(dialog.settingsMode ? "" : dialog.input.characterId || "", dialog.settingsMode ? "" : dialog.input.language || "")
                voiceChoice.currentIndex = dialog.preferred.available ? dialog.speech.voices.findIndex(item => item.id === dialog.preferred.voiceId) : -1
                rate.value = dialog.preferred.rate || 0
                acknowledged.checked = false
            }
        }
    }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; objectName: "nativeSpeechScroll"; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("使用已安装的 Windows 系统桌面声音，无需密钥，不发送台词到外部服务。支持文字朗读、语速，以及本句明确保存的朗读控制。") }
                Label { visible: !dialog.settingsMode; Layout.fillWidth: true; text: qsTr("本次生成台词（%1）").arg(dialog.input.language || "") }
                TextArea {
                    objectName: "speechRequestText"; visible: !dialog.settingsMode; Layout.fillWidth: true
                    text: dialog.input.text || ""; readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                    Accessible.name: qsTr("本次生成的完整台词"); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
                Label { text: qsTr("系统声音") }
                Label {
                    objectName: "nativeSpeechPreference"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#A5A8AE"
                    text: (dialog.preferred.sourceLabel || "") + "：" + (dialog.preferred.voiceName || qsTr("尚未选择"))
                        + (dialog.preferred.voiceId && !dialog.preferred.available ? qsTr("；此声音当前不可用或身份已变化，请重新核对后临时选择。") : qsTr("；本次临时调整不会修改角色选择。"))
                }
                ComboBox {
                    id: voiceChoice; objectName: "nativeSpeechVoice"; Layout.fillWidth: true; model: dialog.speech.voices; textRole: "label"; currentIndex: -1
                    enabled: !dialog.speech.busy && !dialog.speech.previewReady; Accessible.name: qsTr("本机语音声音")
                    displayText: currentIndex < 0 ? qsTr("请选择可用声音") : currentText
                    onActivated: acknowledged.checked = false
                    onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
                RowLayout {
                    Label { text: qsTr("语速（-10 至 10，0 为默认）") }
                    SpinBox { id: rate; objectName: "nativeSpeechRate"; from: -10; to: 10; focusPolicy: Qt.StrongFocus; activeFocusOnTab: true; enabled: !dialog.speech.busy && !dialog.speech.previewReady; Accessible.name: qsTr("本机语音语速"); onValueModified: acknowledged.checked = false }
                }
                Flow {
                    Layout.fillWidth: true; spacing: 6
                    Button { objectName: "refreshNativeSpeechVoices"; text: qsTr("刷新系统声音"); enabled: !dialog.speech.busy && !dialog.speech.previewReady; onClicked: dialog.refresh() }
                    Button { objectName: "saveNativeSpeechDefaults"; text: qsTr("保存为默认设置"); enabled: !dialog.speech.busy && !!dialog.voice.id; onClicked: dialog.speech.saveDefaults(dialog.voice.id, rate.value) }
                }
                Label { visible: !dialog.speech.voices.length && !dialog.speech.busy; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("未找到支持的系统声音。仍可编辑对白或导入录音。") }
                Label {
                    objectName: "nativeSpeechLimitations"; visible: !dialog.settingsMode; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"
                    text: qsTr("下列文字备注仅供对照，不会自动解释成控制参数。显式音高、强调、停顿与替代读法须在“本句朗读控制”中设置；情绪和角色音色表演仍未支持。\n逐句要求：\n%1\n角色声音设定：\n%2")
                        .arg(dialog.demands(dialog.input.delivery || {})).arg(dialog.demands(dialog.input.voiceSettings || {}))
                }
                Label { objectName: "nativeSpeechPlanSummary"; visible: !dialog.settingsMode; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: SpeechPlanSummary.summary(dialog.input.speechPlan) }
                Label { objectName: "nativeSpeechPlanStale"; visible: !dialog.settingsMode && dialog.planStale; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#EF9A9A"; text: qsTr("台词或语言已变化。请关闭本窗口，在“本句朗读控制”中重新核对或清除旧控制后再生成。") }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("请选择与台词相符的语言，跨语言发音质量需试听。单句最多 2000 字符；处理超过 60 秒会请求停止；输出为 16 kHz 单声道 WAV。没有外部服务调用费用，声音的商业使用权仍需自行核实。") }
                CheckBox {
                    id: acknowledged; objectName: "nativeSpeechAcknowledged"; visible: !dialog.settingsMode; Layout.fillWidth: true
                    focusPolicy: Qt.StrongFocus; activeFocusOnTab: true; Accessible.name: text
                    enabled: !dialog.speech.busy && !dialog.speech.previewReady
                    text: qsTr("已核对台词、声音语言、朗读控制与未支持的要求")
                    onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
                Button {
                    objectName: "generateNativeSpeech"; visible: !dialog.settingsMode; text: qsTr("生成试听预览")
                    enabled: !dialog.speech.busy && !dialog.speech.previewReady && !!dialog.voice.id && acknowledged.checked && !!dialog.input.text && !dialog.planStale
                    onClicked: dialog.speech.generate(dialog.voice.id, rate.value, acknowledged.checked)
                    onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
                GroupBox {
                    visible: dialog.speech.previewReady && !dialog.settingsMode; Layout.fillWidth: true; title: qsTr("尚未保留的预览")
                    ColumnLayout {
                        anchors.fill: parent
                        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: qsTr("%1 · %2 秒 · 使用权待确认").arg(dialog.speech.previewInfo.voiceName || "").arg(((dialog.speech.previewInfo.durationMilliseconds || 0) / 1000).toFixed(2)) }
                        TextField { id: candidateTitle; objectName: "nativeSpeechTitle"; Layout.fillWidth: true; maximumLength: 200; Accessible.name: qsTr("生成语音候选名称"); enabled: !dialog.speech.busy; onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                        Flow {
                            Layout.fillWidth: true; spacing: 6
                            Button { objectName: "previewNativeSpeech"; text: qsTr("试听预览"); enabled: !dialog.speech.busy; onClicked: dialog.speech.preview() }
                            Button { objectName: "retainNativeSpeech"; text: qsTr("保留为候选"); enabled: !dialog.speech.busy; onClicked: dialog.speech.retain(candidateTitle.text) }
                            Button { objectName: "discardNativeSpeech"; text: qsTr("放弃预览"); enabled: !dialog.speech.busy; onClicked: dialog.speech.discard() }
                        }
                    }
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.speech.message; color: dialog.speech.status === "failed" || dialog.speech.status === "stale" ? "#EF9A9A" : "#A5A8AE"; Accessible.name: text }
        Label { visible: !dialog.settingsMode; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("关闭窗口会取消进行中的任务并放弃未保留的预览。保留后仍需在候选窗口选择是否采用。") }
        RowLayout {
            Button { objectName: "cancelNativeSpeech"; text: qsTr("停止／取消"); enabled: dialog.speech.busy; onClicked: dialog.speech.cancel() }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
}
