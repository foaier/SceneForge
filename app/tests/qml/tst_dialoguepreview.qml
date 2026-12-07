import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "DialoguePreviewWorkflow"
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
        failOnWarning(/image:\/\/dialogue-preview/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/dialogue-preview-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("音画共同预览", "", "series")); verify(projectController.createScene())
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
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidateId, { shotId: shot, status: "accepted" }))
        var video = projectController.mediaAssets.find(x => x.mediaType === "video").id
        var subtitle = projectController.mediaAssets.find(x => x.mediaType === "subtitle").id
        verify(dialogueMediaCheckController.start(lineId, candidateId, video, subtitle, true))
        tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        verify(dialogueMediaCheckController.compareSubtitle(1, true)); verify(dialogueMediaCheckController.saveSelection(true))
        tryCompare(dialogueMediaCheckController, "busy", false, 10000)
        compare(projectController.dialogueMediaLinkStatus(lineId, candidateId).status, "linked", dialogueMediaCheckController.message)
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        dialoguePreviewController.cancel(); tryCompare(dialoguePreviewController, "busy", false, 10000)
        dialoguePreviewController.reset(); dialogueMediaCheckController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openPreview() {
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog"); tryCompare(manager, "opened", true)
        control(manager.contentItem, "audioDialogue_" + lineId).clicked()
        var audio = findChild(appWindow, "dialogueAudioDialog"); tryCompare(audio, "opened", true)
        control(audio.contentItem, "openDialogueMediaCheck").clicked()
        var check = findChild(appWindow, "dialogueMediaCheckDialog"); tryCompare(check, "opened", true)
        var button = control(check.contentItem, "openDialoguePreview"); verify(button.enabled); button.clicked()
        var dialog = findChild(appWindow, "dialoguePreviewDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function start(dialog) { control(dialog.contentItem, "startDialoguePreview").clicked() }
    function test_actualPictureCaptionAndPlayback() {
        var dialog = openPreview()
        compare(dialoguePreviewController.status, "idle"); verify(!dialoguePreviewController.frameAvailable)
        var saved = JSON.stringify(projectController.dialogueMediaLinkStatus(lineId, candidateId).link)
        start(dialog)
        tryCompare(dialoguePreviewController, "status", "playing", 10000)
        var image = control(dialog.contentItem, "dialoguePreviewImage")
        tryCompare(image, "status", Image.Ready, 1000)
        compare(image.sourceSize.width, 160); compare(image.sourceSize.height, 120)
        var caption = control(dialog.contentItem, "dialoguePreviewCaption")
        tryCompare(caption, "visible", true, 500); compare(caption.text, "天亮后见。")
        verify(dialoguePreviewController.positionSeconds < .8)
        tryVerify(function() { return dialoguePreviewController.positionSeconds >= 0.25 }, 800)
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".dialogue-preview-playing.png")
        tryCompare(dialoguePreviewController, "busy", false, 10000)
        compare(dialoguePreviewController.status, "completed", dialoguePreviewController.message)
        verify(dialoguePreviewController.positionSeconds >= .75); verify(!caption.visible)
        compare(JSON.stringify(projectController.dialogueMediaLinkStatus(lineId, candidateId).link), saved)
        verify(!projectController.audioIoBusy)
        start(dialog); tryCompare(dialoguePreviewController, "status", "playing", 10000)
        control(dialog.contentItem, "stopDialoguePreview").clicked()
        tryCompare(dialoguePreviewController, "busy", false, 10000)
        compare(dialoguePreviewController.status, "cancelled"); verify(!dialoguePreviewController.frameAvailable)
    }
    function test_escapeExitAndStaleContext() {
        var dialog = openPreview(); start(dialog); keyClick(Qt.Key_Escape)
        tryCompare(dialog, "opened", false); tryCompare(dialoguePreviewController, "busy", false, 10000)
        verify(!dialoguePreviewController.frameAvailable)
        dialog.showPreview(lineId, candidateId); tryCompare(dialog, "opened", true); start(dialog)
        appWindow.close(); verify(appWindow.visible); tryCompare(dialoguePreviewController, "busy", false, 10000)
        verify(!projectController.audioIoBusy)
        dialog.showPreview(lineId, candidateId); tryCompare(dialog, "opened", true)
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidateId, { placementSeconds: 0.2 }))
        verify(dialog.stale); verify(!control(dialog.contentItem, "startDialoguePreview").enabled)
        verify(!dialoguePreviewController.frameAvailable)
    }
    function test_keyboardSmallWindowAndNames() {
        var dialog = openPreview()
        for (var name of ["startDialoguePreview", "closeDialoguePreview"]) {
            var state = accessibilityTestProbe.accessibleState(control(dialog.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name)
        }
        var pictureState = accessibilityTestProbe.accessibleState(control(dialog.contentItem, "dialoguePreviewImage"))
        verify(pictureState.name.length > 0)
        appWindow.width = 680; appWindow.height = 560; wait(100)
        var button = control(dialog.contentItem, "closeDialoguePreview"); button.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(button, "activeFocus", true)
        var point = button.mapToItem(dialog.contentItem, 0, 0)
        verify(point.y >= 0 && point.y + button.height <= dialog.contentItem.height)
        keyClick(Qt.Key_Backtab); verify(!button.activeFocus)
    }
}
