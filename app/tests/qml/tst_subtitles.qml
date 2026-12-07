import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SubtitleWorkflow"
    when: windowShown
    property var appWindow: null
    property string lineId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 800 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*Subtitle.*Dialog.qml/)
        failOnWarning(/file:.*DialoguePreviewDialog.qml/)
        failOnWarning(/image:\/\/dialogue-preview/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/subtitles-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("字幕对照", "", "series"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            { text: "天亮后见。", language: "中文", speakerKind: "narration", characterId: "", delivery: {} }, false))
        lineId = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(lineId, localWaveFixture, "录音", "原创静音样例", "authorized", "自有测试样例"))
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        var candidateId = projectController.dialogueAudioSnapshot(lineId).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidateId, {status: "accepted"}))
        appWindow = mainComponent.createObject(null)
        verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        dialoguePreviewController.cancel(); tryCompare(dialoguePreviewController, "busy", false, 10000)
        dialoguePreviewController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openEditor() {
        control(appWindow.contentItem, "openDialogueManager").clicked()
        var manager = findChild(appWindow, "dialogueManagerDialog")
        tryCompare(manager, "opened", true)
        control(manager.contentItem, "createSubtitle_" + lineId).clicked()
        var subtitles = findChild(appWindow, "subtitleManagerDialog")
        tryCompare(subtitles, "opened", true)
        compare(projectController.subtitleTracks.length, 1)
        var segment = projectController.subtitleTracks[0].segments[0]
        control(subtitles.contentItem, "editSubtitle_" + segment.id).clicked()
        var editor = findChild(appWindow, "subtitleSegmentDialog")
        tryCompare(editor, "opened", true)
        return editor
    }
    function test_editReviewAndReopen() {
        var editor = openEditor()
        compare(control(editor.contentItem, "subtitleText").text, "天亮后见。")
        var oldId = String(projectController.subtitleTracks[0].segments[0].id)
        var oldRevision = String(projectController.subtitleTracks[0].segments[0].revisionId)
        control(editor.contentItem, "subtitleText").text = "天亮之后见。"
        control(editor.contentItem, "subtitleStart").text = "100"
        control(editor.contentItem, "confirmSubtitle").checked = true
        control(editor.contentItem, "saveSubtitle").clicked()
        tryCompare(editor, "visible", false)
        var current = projectController.subtitleTracks[0].segments[0]
        compare(current.id, oldId); verify(current.revisionId !== oldRevision)
        compare(current.status, "reviewed"); verify(current.differences.length > 0)
        compare(projectController.dialogueLines[0].text, "天亮后见。")
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(projectController.subtitleTracks[0].segments[0].text, "天亮之后见。")
        editor.showSegment(projectController.subtitleTracks[0].id, current.id)
        tryCompare(editor, "opened", true)
        waitForRendering(appWindow.contentItem)
        var capture = accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".subtitles.png")
        verify(capture.saved)
    }
    function test_invalidStaleAndCancel() {
        var editor = openEditor()
        control(editor.contentItem, "subtitleStart").text = "1.5"
        editor.save(); verify(editor.visible && editor.localError.length > 0)
        control(editor.contentItem, "subtitleStart").text = "0"
        control(editor.contentItem, "subtitleText").text = "未保存字幕"
        verify(projectController.saveDialogueLine(projectController.dialogueLineSnapshot(lineId),
            {text: "改过的台词", language: "中文", speakerKind: "narration", characterId: "", delivery: {}}, false))
        editor.save(); verify(editor.visible && editor.localError.indexOf("已变化") >= 0)
        compare(control(editor.contentItem, "subtitleText").text, "未保存字幕")
        keyClick(Qt.Key_Escape); tryCompare(editor, "visible", false)
        compare(projectController.subtitleTracks[0].segments[0].text, "天亮后见。")
    }
    function test_keyboardAndSmallWindow() {
        var editor = openEditor()
        appWindow.width = 800; appWindow.height = 600
        var names = ["subtitleText", "subtitleStart", "subtitleEnd", "confirmSubtitle", "listenSubtitleDialogue", "previewSubtitlePicture"]
        for (var name of names) {
            var item = control(editor.contentItem, name)
            for (var i = 0; i < 20 && !item.activeFocus; ++i) keyClick(Qt.Key_Tab)
            verify(item.activeFocus, "键盘无法到达 " + name)
            var state = accessibilityTestProbe.accessibleState(item)
            verify(state.name.length > 0 && state.focusable && !state.disabled, "辅助技术无法访问 " + name)
            wait(30)
            var position = item.mapToItem(appWindow.contentItem, 0, 0)
            verify(position.y >= 0 && position.y + item.height <= appWindow.height, "焦点未滚入可见区域 " + name)
        }
        keyClick(Qt.Key_Escape); tryCompare(editor, "visible", false)
    }
    function test_removeDoesNotRemoveAudio() {
        var editor = openEditor()
        var before = projectController.dialogueAudioSnapshot(lineId).candidates[0].id
        control(editor.contentItem, "removeSubtitle").clicked()
        var removal = findChild(appWindow, "removeSubtitleConfirmation")
        tryCompare(removal, "opened", true)
        removal.accept()
        tryCompare(editor, "visible", false)
        compare(projectController.subtitleTracks.length, 0)
        compare(projectController.dialogueAudioSnapshot(lineId).candidates[0].id, before)
    }
    function test_formalSubtitlePicturePreview() {
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        var shot = projectController.shots[0].id
        verify(projectController.importShotMediaAsset(shot, "video", localVideoTimingFixture, "video_reference"))
        var candidate = projectController.dialogueAudioSnapshot(lineId).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidate, {shotId: shot}))
        var editor = openEditor()
        var track = String(projectController.subtitleTracks[0].id), segment = String(projectController.subtitleTracks[0].segments[0].id)
        var launch = control(editor.contentItem, "previewSubtitlePicture")
        verify(launch.enabled)
        control(editor.contentItem, "subtitleText").text = "<b>修改后的字幕</b>"
        verify(!launch.enabled, "未保存字幕不得进入旧版本预览")
        editor.save(); tryCompare(editor, "visible", false)
        editor.showSegment(track, segment); tryCompare(editor, "opened", true)
        launch.clicked()
        var preview = findChild(appWindow, "subtitlePreviewDialog"); tryCompare(preview, "opened", true)
        var selection = control(preview.contentItem, "subtitlePreviewVideo")
        var start = control(preview.contentItem, "startDialoguePreview")
        verify(!start.enabled); compare(selection.currentIndex, 0)
        var state = accessibilityTestProbe.accessibleState(selection)
        verify(state.name.length > 0 && state.focusable && !state.disabled)
        selection.forceActiveFocus(Qt.TabFocusReason); keyClick(Qt.Key_Down)
        compare(selection.currentIndex, 1); verify(start.enabled)
        var before = JSON.stringify(projectController.subtitleTrackSnapshot(track))
        start.clicked(); tryCompare(dialoguePreviewController, "status", "playing", 10000)
        var caption = control(preview.contentItem, "dialoguePreviewCaption")
        tryCompare(caption, "visible", true, 500); compare(caption.text, "<b>修改后的字幕</b>")
        compare(caption.textFormat, Text.PlainText)
        var image = control(preview.contentItem, "dialoguePreviewImage")
        tryCompare(image, "status", Image.Ready, 1000); compare(image.sourceSize.width, 160)
        waitForRendering(appWindow.contentItem)
        var capture = accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".formal-subtitle-preview.png")
        verify(capture.saved)
        compare(capture.width, Math.round(appWindow.width * capture.ratio))
        compare(capture.height, Math.round(appWindow.height * capture.ratio))
        tryCompare(dialoguePreviewController, "busy", false, 10000)
        compare(dialoguePreviewController.status, "completed", dialoguePreviewController.message)
        verify(!caption.visible)
        compare(dialoguePreviewController.report.formalSubtitle.trackId, track)
        compare(JSON.stringify(projectController.subtitleTrackSnapshot(track)), before)
        selection.activated(1); compare(dialoguePreviewController.status, "idle")
        verify(!dialoguePreviewController.frameAvailable)
        start.clicked(); tryCompare(dialoguePreviewController, "status", "playing", 10000)
        keyClick(Qt.Key_Escape); tryCompare(preview, "visible", false)
        tryCompare(dialoguePreviewController, "busy", false, 10000)
        verify(!dialoguePreviewController.frameAvailable)
        preview.showSubtitle(track, segment); tryCompare(preview, "opened", true)
        verify(projectController.saveSubtitleSegment(projectController.subtitleTrackSnapshot(track), segment,
            {text: "新修订", startMilliseconds: 0, endMilliseconds: 800}, false))
        verify(preview.stale); verify(!start.enabled)
    }
    function test_episodeZeroPreviewExplainsMissingTimeline() {
        var editor = openEditor()
        control(editor.contentItem, "previewSubtitlePicture").clicked()
        var preview = findChild(appWindow, "subtitlePreviewDialog"); tryCompare(preview, "opened", true)
        verify(preview.baseline.subtitleError.indexOf("本集零点") >= 0)
        verify(!control(preview.contentItem, "startDialoguePreview").enabled)
        appWindow.width = 680; appWindow.height = 560
        var close = control(preview.contentItem, "closeDialoguePreview")
        close.forceActiveFocus(Qt.TabFocusReason); tryCompare(close, "activeFocus", true)
        var state = accessibilityTestProbe.accessibleState(close)
        verify(state.name.length > 0 && state.focusable && !state.disabled)
        wait(50)
        var point = close.mapToItem(appWindow.contentItem, 0, 0)
        verify(point.y >= 0 && point.y + close.height <= appWindow.height)
        keyClick(Qt.Key_Escape); tryCompare(preview, "visible", false)
    }
    function test_removedSegmentPreviewKeepsEditorWithError() {
        var editor = openEditor()
        verify(projectController.removeSubtitleSegment(projectController.subtitleTrackSnapshot(editor.baseline.track.id), editor.segment.id))
        control(editor.contentItem, "previewSubtitlePicture").clicked()
        verify(editor.visible && editor.localError.length > 0)
        verify(!findChild(appWindow, "subtitlePreviewDialog").visible)
        compare(control(editor.contentItem, "subtitleText").text, "天亮后见。")
    }
}
