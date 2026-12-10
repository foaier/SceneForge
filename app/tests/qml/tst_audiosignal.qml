import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "AudioSignalWorkflow"
    when: windowShown
    property var appWindow: null
    property string lineId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 940 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*(AudioSignal|AudioCandidate).*qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/signal-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("声音片段检查", "", "series"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text:"天亮后见。", language:"中文", speakerKind:"narration", characterId:"", delivery:{}}, false))
        lineId = projectController.dialogueLines[0].id
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        audioSignalCheckController.reset(); tryCompare(audioSignalCheckController,"busy",false,10000)
        dialogueAudioController.cancel(); soundAudioController.cancel()
        tryCompare(dialogueAudioController,"busy",false,10000); tryCompare(soundAudioController,"busy",false,10000)
        if (appWindow) appWindow.destroy()
        appWindow = null; projectController.retrySave(); tryCompare(projectController,"saveStatus","saved",5000)
        verify(projectController.closeProject())
    }
    function openDialogue() {
        verify(dialogueAudioController.importRecording(lineId,localWaveFixture,"录音样例","原创静音","unknown",""))
        tryCompare(dialogueAudioController,"busy",false,10000); compare(dialogueAudioController.status,"completed")
        control(appWindow.contentItem,"openDialogueManager").clicked()
        var manager=findChild(appWindow,"dialogueManagerDialog"); tryCompare(manager,"opened",true)
        control(manager.contentItem,"audioDialogue_"+lineId).clicked()
        var candidate=findChild(appWindow,"dialogueAudioDialog"); tryCompare(candidate,"opened",true)
        control(candidate.contentItem,"openAudioSignalCheck").clicked()
        var dialog=findChild(candidate,"audioSignalCheckDialog"); tryCompare(dialog,"opened",true)
        return dialog
    }
    function run(dialog) {
        control(dialog.contentItem,"startAudioSignalCheck").clicked()
        tryCompare(audioSignalCheckController,"busy",false,10000)
        verify(!!audioSignalCheckController.report.checkedAt,audioSignalCheckController.message)
        verify(audioSignalCheckController.report.findings.some(item=>item.rule==="silent"))
        verify(control(dialog.contentItem,"audioSignalIntegratedLoudness").text.indexOf("BS.1770-4")>=0)
        verify(control(dialog.contentItem,"audioSignalChannel_0").text.indexOf("4×真峰值估计") >= 0)
        verify(control(dialog.contentItem,"audioSignalLimits").text.indexOf("LUFS") >= 0)
    }
    function test_dialogueMeasurementInvalidationAndCancel() {
        var dialog=openDialogue(), before=JSON.stringify(projectController.dialogueAudioSnapshot(lineId))
        run(dialog); compare(JSON.stringify(projectController.dialogueAudioSnapshot(lineId)),before)
        verify(control(dialog.contentItem,"audioSignalChannel_0").text.indexOf("无信号")>=0)
        control(dialog.contentItem,"previewSignalCandidate").clicked(); tryCompare(dialogueAudioController,"busy",false,5000)
        compare(dialogueAudioController.status,"completed",dialogueAudioController.message)
        var candidateId=audioSignalCheckController.selection.id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId),candidateId,{clipStartSeconds:0.1,clipEndSeconds:0.4}))
        compare(audioSignalCheckController.report.checkedAt,undefined)
        control(dialog.contentItem,"startAudioSignalCheck").clicked(); verify(!audioSignalCheckController.busy)
        dialog.close(); tryCompare(dialog,"visible",false)
        var candidate=findChild(appWindow,"dialogueAudioDialog")
        control(candidate.contentItem,"refreshDialogueAudio").clicked()
        control(candidate.contentItem,"openAudioSignalCheck").clicked(); tryCompare(dialog,"opened",true)
        run(dialog); compare(audioSignalCheckController.report.firstFrame,1600)
        control(dialog.contentItem,"startAudioSignalCheck").clicked()
        control(dialog.contentItem,"cancelAudioSignalCheck").clicked()
        tryCompare(audioSignalCheckController,"busy",false,10000); compare(audioSignalCheckController.report.checkedAt,undefined)
        keyClick(Qt.Key_Escape); tryCompare(dialog,"visible",false)
    }
    function test_soundCandidateUsesSavedRange() {
        verify(projectController.saveSoundCue(projectController.soundCueSnapshot(""),{title:"风声",category:"ambience",gain:0,muted:true}))
        var cueId=projectController.soundCues[0].id
        verify(soundAudioController.importRecording(cueId,floatWaveFixture,"声音候选","原创静音","unknown",""))
        tryCompare(soundAudioController,"busy",false,10000); compare(soundAudioController.status,"completed")
        control(appWindow.contentItem,"openSoundManager").clicked()
        var manager=findChild(appWindow,"soundManagerDialog"); tryCompare(manager,"opened",true)
        manager.load(cueId)
        control(manager.contentItem,"openSoundCandidates").clicked()
        var candidate=findChild(appWindow,"soundCandidateDialog"); tryCompare(candidate,"opened",true)
        control(candidate.contentItem,"openAudioSignalCheck").clicked()
        var dialog=findChild(candidate,"audioSignalCheckDialog"); tryCompare(dialog,"opened",true)
        run(dialog); compare(audioSignalCheckController.report.frameCount,4800)
        compare(projectController.soundCues[0].gain,0); verify(projectController.soundCues[0].muted)
    }
    function test_applicationCloseCancelsCheck() {
        var dialog=openDialogue()
        control(dialog.contentItem,"startAudioSignalCheck").clicked()
        verify(audioSignalCheckController.busy); verify(projectController.audioIoBusy)
        appWindow.close()
        verify(appWindow.visible)
        tryCompare(audioSignalCheckController,"busy",false,10000)
        verify(!projectController.audioIoBusy)
        compare(audioSignalCheckController.report.checkedAt,undefined)
        verify(audioSignalCheckController.message.indexOf("取消")>=0,audioSignalCheckController.message)
    }
    function test_keyboardSmallWindowAndScale() {
        var dialog=openDialogue(); run(dialog)
        for (var name of ["startAudioSignalCheck","audioSignalChannel_0","audioSignalLimits","closeAudioSignalCheck"]) {
            var state=accessibilityTestProbe.accessibleState(control(dialog.contentItem,name))
            verify(state.name.length>0 && state.focusable,name)
        }
        var target=control(dialog.contentItem,"audioSignalChannel_0")
        for(var i=0;i<40&&!target.activeFocus;++i) keyClick(Qt.Key_Tab)
        verify(target.activeFocus)
        appWindow.width=820; appWindow.height=640
        target=control(dialog.contentItem,"audioSignalLimits"); target.forceActiveFocus(Qt.TabFocusReason); wait(100)
        var scroll=control(dialog.contentItem,"audioSignalScroll"), point=target.mapToItem(scroll,0,0)
        verify(point.y>=-1&&point.y+target.height<=scroll.height+1,"Signal focus cropped")
        appWindow.width=1100; appWindow.height=940; waitForRendering(appWindow.contentItem)
        var capture=accessibilityTestProbe.captureWindow(appWindow,documentImportScreenshotPath+".audio-signal.png")
        verify(capture.saved); compare(capture.width,Math.round(appWindow.width*capture.ratio)); compare(capture.height,Math.round(appWindow.height*capture.ratio))
    }
}
