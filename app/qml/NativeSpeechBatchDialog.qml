import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "SpeechPlanSummary.js" as SpeechPlanSummary

Dialog {
    id: dialog
    objectName: "nativeSpeechBatchDialog"
    required property var projects
    required property var batch
    required property var speech
    property var groups: []
    property var selectedGroup: ({})
    property var preferred: ({})
    property bool refreshing: false
    property string localError: ""
    title: qsTr("按角色批量生成对白")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(880, parent.width - 32); height: Math.min(800, parent.height - 32); closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"; palette.base: "#1E2023"
    palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"; palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function showBatch() {
        if (batch.busy || speech.busy) return
        var list = []
        for (var line of projects.dialogueLines) {
            if (line.speakerKind === "unassigned" || line.characterMissing) continue
            var group = list.find(item => item.kind === line.speakerKind && item.id === line.characterId && item.language.toLowerCase() === line.language.trim().toLowerCase())
            if (group) group.count += 1
            else list.push({kind: line.speakerKind, id: line.characterId, language: line.language.trim(), count: 1,
                label: (line.speakerKind === "narration" ? qsTr("旁白") : line.characterName) + " · " + line.language})
        }
        groups = list; groupChoice.currentIndex = list.length ? 0 : -1; selectedGroup = list[0] || ({})
        first.value = 1; count.value = 20; rate.value = speech.defaultRate; acknowledged.checked = false; localError = ""
        open(); refreshing = speech.refreshVoices()
    }
    function applyPreferred() {
        preferred = speech.preferredVoice(selectedGroup.id || "", selectedGroup.language || "")
        voiceChoice.currentIndex = preferred.available ? speech.voices.findIndex(item => item.id === preferred.voiceId) : -1
        rate.value = preferred.rate || 0
        acknowledged.checked = false
    }
    function demands(input) {
        var values = []
        for (var map of [input.delivery || {}, input.voiceSettings || {}])
            for (var key in map) if (String(map[key]).trim()) values.push(String(map[key]))
        return values.length ? values.join("；") : qsTr("未填写表演要求")
    }
    function voiceId() { return voiceChoice.currentIndex >= 0 ? speech.voices[voiceChoice.currentIndex].id : "" }
    function statusText(status) {
        var labels = {prepared: "待生成", queued: "排队中", refreshing: "读取声音", configured: "声音就绪", generating: "生成中",
            ready: "预览待保留", completed: "已保留为候选", cancelled: "已取消", cancelling: "停止中", failed: "失败", stale: "内容变化需重载",
            retaining: "保留中", reading: "读取预览", playing: "试听中", idle: "已放弃预览"}
        return labels[status] || status
    }
    onClosed: { batch.discard(); if (refreshing) speech.cancel() }
    Connections {
        target: dialog.speech
        function onChanged() {
            if (dialog.refreshing && !dialog.speech.busy) {
                dialog.refreshing = false
                dialog.applyPreferred()
            }
        }
    }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; objectName: "nativeSpeechBatchScroll"; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("选定本集的角色或旁白及语言，再核对下面的完整台词。每批最多 20 句；取消保留已完成预览，逐项试听、保留和重试。不会自动采用。") }
                ComboBox {
                    id: groupChoice; objectName: "speechBatchGroup"; Layout.fillWidth: true; model: dialog.groups; textRole: "label"
                    enabled: !dialog.batch.busy && !dialog.batch.rows.length; Accessible.name: qsTr("批次角色与语言")
                    onActivated: { dialog.selectedGroup = dialog.groups[currentIndex]; dialog.applyPreferred() }
                }
                RowLayout {
                    Label { text: qsTr("起始句") }
                    SpinBox { id: first; objectName: "speechBatchFirst"; from: 1; to: Math.max(1, dialog.selectedGroup.count || 1); enabled: !dialog.batch.busy && !dialog.batch.rows.length; focusPolicy: Qt.StrongFocus; Accessible.name: qsTr("批次起始句") }
                    Label { text: qsTr("句数") }
                    SpinBox { id: count; objectName: "speechBatchCount"; from: 1; to: 20; value: 20; enabled: !dialog.batch.busy && !dialog.batch.rows.length; focusPolicy: Qt.StrongFocus; Accessible.name: qsTr("批次数量") }
                }
                Button {
                    objectName: "prepareSpeechBatch"; text: qsTr("列出本批台词"); enabled: !dialog.batch.busy && !dialog.batch.rows.length && !!dialog.selectedGroup.kind
                    onClicked: {
                        dialog.localError = ""
                        if (!dialog.batch.prepare(dialog.selectedGroup.kind, dialog.selectedGroup.id, dialog.selectedGroup.language, first.value - 1, count.value)) dialog.localError = dialog.batch.message
                    }
                }
                ComboBox {
                    id: voiceChoice; objectName: "speechBatchVoice"; Layout.fillWidth: true; model: dialog.speech.voices; textRole: "label"; currentIndex: -1
                    enabled: !dialog.batch.busy && !dialog.speech.busy; Accessible.name: qsTr("本批系统声音")
                    displayText: currentIndex < 0 ? qsTr("请选择本批声音") : currentText
                    onActivated: acknowledged.checked = false
                }
                Label { visible: !dialog.speech.busy && !dialog.speech.voices.length; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.speech.message || qsTr("没有可用的系统声音，可继续编辑或导入录音。"); color: "#D8B575" }
                Label {
                    objectName: "speechBatchPreference"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#A5A8AE"
                    text: (dialog.preferred.sourceLabel || "") + "：" + (dialog.preferred.voiceName || qsTr("尚未选择"))
                        + (dialog.preferred.voiceId && !dialog.preferred.available ? qsTr("；此声音当前不可用或身份已变化，请重新核对。") : qsTr("；本批临时调整不会修改角色选择。"))
                }
                RowLayout {
                    Label { text: qsTr("语速（-10 至 10）") }
                    SpinBox { id: rate; objectName: "speechBatchRate"; from: -10; to: 10; enabled: !dialog.batch.busy; focusPolicy: Qt.StrongFocus; Accessible.name: qsTr("本批语速"); onValueModified: acknowledged.checked = false }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#D8B575"; text: qsTr("本批执行普通文字、语速及每句明确保存的朗读控制。自由文字备注不会自动变成停顿、音高、强调或读法参数；情绪/音色表演未支持。请核对下面各句控制和声音语言。无需外部调用费用，商业使用权待确认。每句最多 2000 字符、60 秒处理时间，批次预览最多 128 MiB。") }
                CheckBox { id: acknowledged; objectName: "speechBatchAcknowledged"; text: qsTr("已核对本批台词、声音语言及未支持的要求"); Accessible.name: text; focusPolicy: Qt.StrongFocus; enabled: !dialog.batch.busy; onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                Button {
                    objectName: "generateSpeechBatch"; text: qsTr("生成本批未开始的对白"); enabled: !dialog.batch.busy && !dialog.speech.busy && !!dialog.voiceId() && acknowledged.checked && dialog.batch.rows.some(item => !item.attempted)
                    onClicked: dialog.batch.generate(dialog.voiceId(), rate.value, acknowledged.checked)
                }
                Repeater {
                    model: dialog.batch.rows
                    delegate: Frame {
                        id: row; required property var modelData; required property int index; Layout.fillWidth: true
                        background: Rectangle { color: "#222428"; border.color: "#3A3D42"; radius: 5 }
                        ColumnLayout {
                            anchors.fill: parent
                            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("第 %1 句 · %2").arg(first.value + row.index).arg(dialog.statusText(row.modelData.status)) }
                            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: row.modelData.input.text }
                            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#D8B575"; text: qsTr("未执行要求：%1").arg(dialog.demands(row.modelData.input)) }
                            Label { objectName: "speechBatchPlan_" + row.index; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: SpeechPlanSummary.summary(row.modelData.input.speechPlan) }
                            Label {
                                visible: !!row.modelData.input.speechPlan && (row.modelData.input.speechPlan.sourceText !== row.modelData.input.text || row.modelData.input.speechPlan.sourceLanguage.toLowerCase() !== row.modelData.input.language.toLowerCase())
                                Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#EF9A9A"; text: qsTr("本句朗读控制已过期，将拒绝生成。请先重新核对或清除，其他句可继续。")
                            }
                            Label { visible: row.modelData.previewReady; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: (row.modelData.previewInfo.voiceName || "") + qsTr(" · 语速 %1 · %2 秒").arg(row.modelData.previewInfo.rate || 0).arg(((row.modelData.previewInfo.durationMilliseconds || 0) / 1000).toFixed(2)) }
                            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: row.modelData.message; color: row.modelData.status === "failed" || row.modelData.status === "stale" ? "#EF9A9A" : "#A5A8AE" }
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                Button { objectName: "previewSpeechBatch_" + row.index; text: qsTr("试听"); enabled: !dialog.batch.busy && row.modelData.previewReady; onClicked: dialog.batch.preview(row.index); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                                Button { objectName: "retainSpeechBatch_" + row.index; text: qsTr("保留为候选"); enabled: !dialog.batch.busy && row.modelData.previewReady; onClicked: dialog.batch.retain(row.index, qsTr("本机语音 · ") + row.modelData.input.text.slice(0, 32)); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                                Button { objectName: "retrySpeechBatch_" + row.index; text: qsTr("只重新生成此句"); enabled: !dialog.batch.busy && !row.modelData.previewReady && !row.modelData.completed && row.modelData.attempted && !!dialog.voiceId() && acknowledged.checked; onClicked: dialog.batch.retry(row.index, dialog.voiceId(), rate.value, acknowledged.checked) }
                                Button { objectName: "discardSpeechBatch_" + row.index; text: qsTr("放弃此预览"); enabled: !dialog.batch.busy && row.modelData.previewReady; onClicked: dialog.batch.discardRow(row.index) }
                            }
                        }
                    }
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#A5A8AE"; text: dialog.localError || dialog.batch.message; Accessible.name: text }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("关闭或放弃批次会清除未保留的临时预览；已保留的候选仍在作品中。内容变化的句子需重新列出范围后确认。") }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Button { objectName: "cancelSpeechBatch"; text: qsTr("停止批次／试听"); enabled: dialog.batch.busy; onClicked: dialog.batch.cancel() }
            Button { objectName: "discardSpeechBatch"; text: qsTr("放弃剩余预览，重新选择范围"); enabled: !dialog.batch.busy; onClicked: { dialog.batch.discard(); acknowledged.checked = false } }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
}
