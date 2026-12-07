import QtQuick

AudioCandidateDialog {
    id: dialog
    onGenerateSpeech: function(lineId) { speechDialog.showLine(lineId) }
    NativeSpeechDialog { id: speechDialog; speech: speechGenerationController }
    onEditSpeechPlan: function(lineId) { speechPlan.showLine(lineId) }
    SpeechPlanDialog { id: speechPlan; projects: dialog.projects; onSaved: dialog.reload(dialog.selected.id || "") }
    onSelectRoleVoice: function(lineId, candidateId) { voiceSelection.showCandidate(lineId, candidateId) }
    VoiceSelectionDialog {
        id: voiceSelection; projects: dialog.projects; audio: dialog.audio
        onSaved: dialog.reload(dialog.selected.id || "")
    }
    Connections {
        target: speechGenerationController
        function onChanged() {
            if (dialog.visible && !dialog.dirty && speechGenerationController.status === "completed") dialog.reload("")
        }
    }
    onInspectMedia: function(lineId, candidateId) { mediaCheck.showCheck(lineId, candidateId) }
    DialogueMediaCheckDialog { id: mediaCheck; projects: dialog.projects; checker: dialogueMediaCheckController }
}
