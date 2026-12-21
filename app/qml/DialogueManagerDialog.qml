import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

Dialog {
    id: dialog
    function decideTranslation(lineId, status) {
        const success = projects.setDialogueTranslationStatus(projects.dialogueLineSnapshot(lineId), status)
        localError = success ? "" : projects.errorMessage
    }
    objectName: "dialogueManagerDialog"
    required property var projects
    required property var audio
    required property var previewController
    property string localError: ""
    function showOrigin(lineId, candidateId) {
        var snapshot = projects.dialogueAudioSnapshot(lineId)
        if (!snapshot.line || snapshot.line.id !== lineId || candidateId && !(snapshot.candidates || []).some(function(item) { return item.id === candidateId })) return false
        audioEditor.showLine(lineId); if (candidateId) audioEditor.reload(candidateId)
        return true
    }
    function showSubtitleOrigin(trackId) {
        if (!projects.subtitleTracks.some(function(track) { return track.id === trackId })) return false
        subtitles.showTrack(trackId); return true
    }
    title: qsTr("逐句对白 · ") + projects.currentEpisodeTitle
    modal: true; focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(900, parent.width - 32)
    height: Math.min(700, parent.height - 32)
    closePolicy: Popup.CloseOnEscape
    SubtitleManagerDialog { id: subtitles; parent: dialog.parent; projects: dialog.projects; previewController: dialog.previewController; onInspectLine: function(lineId) { audioEditor.showLine(lineId) } }
    DialogueEditorDialog { id: editor; projects: dialog.projects }
    DialogueAudioDialog { id: audioEditor; parent: dialog.parent; projects: dialog.projects; audio: dialog.audio }
    NativeSpeechBatchDialog { id: speechBatch; projects: dialog.projects; batch: speechBatchController; speech: speechGenerationController }
    DialogueAudioReviewDialog { id: audioReview; projects: dialog.projects; onInspectLine: function(lineId) { audioEditor.showLine(lineId) } }
    Dialog {
        id: removal
        objectName: "removeDialogueConfirmation"
        property var baseline: ({})
        title: qsTr("移除此条对白？")
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label { text: qsTr("移除此条表演台词及其录音候选记录，原剧本和录音原件保持不变。有关联译文时需先移除译文。"); wrapMode: Text.Wrap; width: 360 }
        onAccepted: if (!dialog.projects.removeDialogueLine(baseline)) dialog.localError = dialog.projects.errorMessage
    }
    contentItem: ColumnLayout {
        spacing: 12
        Label { Layout.fillWidth: true; text: qsTr("从剧本段落建立对白，或直接添加手工台词。每条对白可分别指定角色、表达要求和译文。"); wrapMode: Text.Wrap; color: Theme.secondary }
        RowLayout {
            Layout.fillWidth: true
            ComboBox { id: source; objectName: "dialogueSourceChoice"; displayText: count === 0 ? qsTr("暂无可选的剧本段落") : currentText; Accessible.name: qsTr("对白剧本来源"); Layout.fillWidth: true; model: dialog.projects.dialogueSourceChoices; textRole: "label" }
            Button {
                objectName: "createDialogueFromScript"; text: qsTr("从所选段落添加"); enabled: source.currentIndex >= 0
                onClicked: { var choice = source.model[source.currentIndex]; editor.showSnapshot(dialog.projects.newDialogueSnapshot(choice.blockId, choice.versionId, "")) }
            }
            Button { objectName: "createManualDialogue"; icon.source: "icons/plus.svg"; primaryAction: true; text: qsTr("手工添加"); onClicked: editor.showSnapshot(dialog.projects.newDialogueSnapshot("", "", "")) }
        }
        ScrollView {
            id: list
            Layout.fillWidth: true; Layout.fillHeight: true
            contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: list.availableWidth
                Label {
                    visible: dialog.projects.dialogueLines.length === 0
                    Layout.fillWidth: true
                    padding: 24
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("还没有对白。选择一个剧本段落，或点击“手工添加”写下第一句台词。")
                    color: Theme.secondary
                    background: Rectangle { color: Theme.field; radius: 8 }
                }
                Repeater {
                    model: dialog.projects.dialogueLines
                    delegate: Frame {
                        required property var modelData
                        Layout.fillWidth: true
                        background: Rectangle { color: Theme.field; border.color: Theme.border; radius: 5 }
                        ColumnLayout {
                            anchors.fill: parent
                            Label {
                                Layout.fillWidth: true
                                text: modelData.language + " · " + (modelData.speakerKind === "narration" ? qsTr("旁白") : modelData.characterName || qsTr("说话人待确认")) + (modelData.originalLineId ? qsTr(" · 译文") : "")
                                textFormat: Text.PlainText; wrapMode: Text.Wrap
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: !!modelData.originalLineId
                                text: modelData.translationStatus === "accepted" ? qsTr("已接受")
                                    : modelData.translationStatus === "rejected" ? qsTr("已拒绝，保留候选记录") : qsTr("待复核候选")
                                color: modelData.translationStatus === "accepted" ? "#91C9A1" : Theme.warning
                            }
                            Label { Layout.fillWidth: true; text: modelData.text; textFormat: Text.PlainText; wrapMode: Text.Wrap }
                            Label {
                                Layout.fillWidth: true
                                visible: modelData.sourceStatus === "changed" || modelData.sourceStatus === "missing" || modelData.translationStale || modelData.characterMissing
                                text: [modelData.sourceStatus === "changed" ? qsTr("剧本来源已变化") : "", modelData.sourceStatus === "missing" ? qsTr("原来源已不存在") : "", modelData.translationStale ? qsTr("译文需复核") : "", modelData.characterMissing ? qsTr("原角色已删除") : ""].filter(item => item.length > 0).join("；")
                                wrapMode: Text.Wrap; color: Theme.warning
                            }
                            Flow {
                                Layout.fillWidth: true
                                spacing: 6
                                Button { objectName: "editDialogue_" + modelData.id; text: qsTr("编辑与对照"); onClicked: editor.showSnapshot(dialog.projects.dialogueLineSnapshot(modelData.id)) }
                                Button { objectName: "audioDialogue_" + modelData.id; text: qsTr("录音与候选"); onClicked: audioEditor.showLine(modelData.id) }
                                Button { objectName: "translateDialogue_" + modelData.id; text: qsTr("添加译文"); visible: !modelData.originalLineId; onClicked: editor.showSnapshot(dialog.projects.newDialogueSnapshot("", "", modelData.id)) }
                                Button {
                                    objectName: "acceptTranslation_" + modelData.id
                                    text: qsTr("接受译文")
                                    visible: !!modelData.originalLineId && modelData.translationStatus !== "accepted"
                                    enabled: !modelData.translationStale
                                    onClicked: dialog.decideTranslation(modelData.id, "accepted")
                                }
                                Button {
                                    objectName: "rejectTranslation_" + modelData.id
                                    text: qsTr("拒绝候选")
                                    visible: !!modelData.originalLineId && modelData.translationStatus !== "rejected"
                                    onClicked: dialog.decideTranslation(modelData.id, "rejected")
                                }
                                Button {
                                    objectName: "retranslateDialogue_" + modelData.id
                                    text: qsTr("重新翻译")
                                    visible: !!modelData.originalLineId
                                    Accessible.name: qsTr("基于原句新建译文候选")
                                    onClicked: editor.showSnapshot(dialog.projects.newDialogueSnapshot("", "", modelData.originalLineId), modelData.language, modelData.translationSettings)
                                }
                                Button { objectName: "createSubtitle_" + modelData.id; text: qsTr("创建字幕"); Accessible.name: qsTr("创建字幕：") + modelData.text.slice(0, 40); onClicked: {
                                    if (dialog.projects.createSubtitleFromDialogue(dialog.projects.dialogueAudioSnapshot(modelData.id))) { dialog.localError = ""; subtitles.open() }
                                    else dialog.localError = dialog.projects.errorMessage
                                } }
                                Button { objectName: "removeDialogue_" + modelData.id; text: qsTr("移除"); onClicked: { removal.baseline = dialog.projects.dialogueLineSnapshot(modelData.id); removal.open() } }
                            }
                        }
                    }
                }
            }
        }
        Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.localError || dialog.audio.message; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: dialog.localError || dialog.audio.status === "failed" ? Theme.error : Theme.secondary }
        RowLayout {
            Button { objectName: "openSubtitleManager"; text: qsTr("字幕对照…"); Accessible.name: text; onClicked: subtitles.open() }
            Button { objectName: "checkDialogueAudio"; text: qsTr("按语言检查录音"); enabled: dialog.projects.dialogueLines.length > 0; onClicked: audioReview.showReview() }
            Button { objectName: "openSpeechBatch"; text: qsTr("按角色生成对白…"); enabled: dialog.projects.dialogueLines.length > 0; onClicked: speechBatch.showBatch() }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
}
