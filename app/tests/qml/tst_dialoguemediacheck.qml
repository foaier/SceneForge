import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "DialogueMediaCheckWorkflow"
    when: windowShown
    property var appWindow: null
    property string lineId: ""
    property string candidateId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 900 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*Dialogue.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/media-check-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("媒体对照", "", "series"))
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        var shot = projectController.shots[0].id
        verify(projectController.importShotMediaAsset(shot, "video", localVideoTimingFixture, "video_reference"))
        verify(projectController.importShotMediaAsset(shot, "subtitle", localSubtitleTimingFixture, "subtitle_reference"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "天亮后见。", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        lineId = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(lineId, localWaveFixture, "本人录音", "原创静音样例", "unknown", ""))
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        candidateId = projectController.dialogueAudioSnapshot(lineId).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidateId, { shotId: shot, placementSeconds: 0 }))
        appWindow = mainComponent.createObject(null)
        verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        dialogueMediaCheckController.cancel(); tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        dialogueMediaCheckController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openCheck() {
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog")
        tryCompare(manager, "opened", true)
        control(manager.contentItem, "audioDialogue_" + lineId).clicked()
        var audio = findChild(appWindow, "dialogueAudioDialog"); tryCompare(audio, "opened", true)
        control(audio.contentItem, "openDialogueMediaCheck").clicked()
        var dialog = findChild(appWindow, "dialogueMediaCheckDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function selectFile(dialog, name, index) {
        var field = control(dialog.contentItem, name); field.currentIndex = index; field.activated(index)
    }
    function test_actualVideoAndExplicitSubtitle() {
        var dialog = openCheck(), start = control(dialog.contentItem, "startDialogueMediaCheck")
        verify(!start.enabled)
        selectFile(dialog, "mediaCheckVideo", 1)
        selectFile(dialog, "mediaCheckSubtitle", 1)
        verify(!start.enabled)
        var scope = control(dialog.contentItem, "mediaCheckSubtitleScope"); scope.checked = true; scope.toggled()
        verify(start.enabled); start.clicked()
        tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        compare(dialogueMediaCheckController.report.frameCount, 25, dialogueMediaCheckController.message)
        compare(dialogueMediaCheckController.report.language, "中文")
        compare(Object.keys(dialogueMediaCheckController.comparison).length, 0)
        selectFile(dialog, "mediaCheckCue", 1)
        control(dialog.contentItem, "compareDialogueSubtitle").clicked()
        compare(dialogueMediaCheckController.comparison.cue.text, "天亮后见。")
        compare(dialogueMediaCheckController.comparison.findings.length, 0)
        selectFile(dialog, "mediaCheckCue", 2)
        compare(Object.keys(dialogueMediaCheckController.comparison).length, 0)
        control(dialog.contentItem, "compareDialogueSubtitle").clicked()
        verify(dialogueMediaCheckController.comparison.findings.some(x => x.rule === "subtitle_no_overlap"))
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".dialogue-media-check.png")
        dialog.close(); tryCompare(dialog, "opened", false)
        compare(Object.keys(dialogueMediaCheckController.report).length, 0)
    }
    function test_cancelAndContextChange() {
        var dialog = openCheck(); selectFile(dialog, "mediaCheckVideo", 1)
        control(dialog.contentItem, "startDialogueMediaCheck").clicked()
        verify(dialogueMediaCheckController.busy)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "opened", false); tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        compare(Object.keys(dialogueMediaCheckController.report).length, 0)
        dialog.showCheck(lineId, candidateId); tryCompare(dialog, "opened", true)
        selectFile(dialog, "mediaCheckVideo", 1)
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidateId, { placementSeconds: 0.4 }))
        verify(dialog.stale && !control(dialog.contentItem, "startDialogueMediaCheck").enabled)
        control(dialog.contentItem, "refreshDialogueMediaCheck").clicked()
        verify(!dialog.stale)
        selectFile(dialog, "mediaCheckVideo", 1); control(dialog.contentItem, "startDialogueMediaCheck").clicked()
        appWindow.close()
        verify(appWindow.visible)
        tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        compare(Object.keys(dialogueMediaCheckController.report).length, 0)
    }
    function test_accessibilityAndSmallWindowFocus() {
        var dialog = openCheck(); appWindow.width = 680; appWindow.height = 560
        for (var name of ["mediaCheckVideo", "mediaCheckSubtitle", "startDialogueMediaCheck", "refreshDialogueMediaCheck"]) {
            var field = control(dialog.contentItem, name)
            var info = accessibilityTestProbe.accessibleState(field)
            verify(info.name && info.name.length > 0, name)
        }
        var refresh = control(dialog.contentItem, "refreshDialogueMediaCheck")
        refresh.forceActiveFocus(Qt.TabFocusReason); tryCompare(refresh, "activeFocus", true)
        var video = control(dialog.contentItem, "mediaCheckVideo")
        video.forceActiveFocus(Qt.TabFocusReason); tryCompare(video, "activeFocus", true)
        wait(80)
        var point = video.mapToItem(dialog.contentItem, 0, 0)
        verify(point.y >= 0 && point.y + video.height <= dialog.contentItem.height)
    }
    function test_saveReopenRecheckAndRemoveRelation() {
        var dialog = openCheck()
        selectFile(dialog, "mediaCheckVideo", 1); selectFile(dialog, "mediaCheckSubtitle", 1)
        var scope = control(dialog.contentItem, "mediaCheckSubtitleScope"); scope.checked = true; scope.toggled()
        control(dialog.contentItem, "startDialogueMediaCheck").clicked(); tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        var save = control(dialog.contentItem, "saveDialogueMediaLink"); verify(!save.enabled)
        selectFile(dialog, "mediaCheckCue", 1); control(dialog.contentItem, "compareDialogueSubtitle").clicked()
        verify(save.enabled); save.clicked(); tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        compare(projectController.dialogueMediaLinkStatus(lineId, candidateId).status, "linked", dialogueMediaCheckController.message)
        compare(dialog.baseline.savedSelection.status, "linked")
        verify(control(dialog.contentItem, "savedDialogueMediaLink").text.indexOf("天亮后见。") >= 0)
        dialog.close(); tryCompare(dialog, "opened", false)
        var path = projectController.currentProjectPath
        appWindow.destroy(); appWindow = null
        verify(projectController.closeProject()); verify(projectController.openProject(path))
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
        dialog = openCheck()
        compare(control(dialog.contentItem, "mediaCheckVideo").currentIndex, 1)
        verify(!control(dialog.contentItem, "mediaCheckSubtitleScope").checked)
        var recheck = control(dialog.contentItem, "recheckSavedDialogueMedia"); verify(recheck.enabled); recheck.clicked()
        tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        compare(dialogueMediaCheckController.comparison.cue.index, 1, dialogueMediaCheckController.message)
        compare(control(dialog.contentItem, "mediaCheckCue").currentIndex, 1)
        for (var name of ["saveDialogueMediaLink", "recheckSavedDialogueMedia", "removeSavedDialogueMedia"]) {
            var state = accessibilityTestProbe.accessibleState(control(dialog.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name)
        }
        appWindow.width = 680; appWindow.height = 560
        var saveButton = control(dialog.contentItem, "saveDialogueMediaLink")
        saveButton.forceActiveFocus(Qt.TabFocusReason); tryCompare(saveButton, "activeFocus", true); wait(100)
        var point = saveButton.mapToItem(dialog.contentItem, 0, 0)
        verify(point.y >= 0 && point.y + saveButton.height <= dialog.contentItem.height, "保存关联焦点被裁剪")
        appWindow.width = 1100; appWindow.height = 900
        waitForRendering(appWindow.contentItem); grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".dialogue-media-link.png")
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidateId, { placementSeconds: 0.2 }))
        verify(dialog.stale && !recheck.enabled)
        control(dialog.contentItem, "refreshDialogueMediaCheck").clicked()
        compare(dialog.baseline.savedSelection.status, "needs_review"); verify(!recheck.enabled)
        control(dialog.contentItem, "removeSavedDialogueMedia").clicked()
        compare(dialog.baseline.savedSelection.status, "unlinked")
        compare(projectController.dialogueMediaLinkStatus(lineId, candidateId).status, "unlinked")
    }
}
