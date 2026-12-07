import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SoundMixPreviewWorkflow"
    when: windowShown
    property var appWindow: null
    property string cueId: ""
    property string shotId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 900 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*Sound.*Dialog.qml/)
        failOnWarning(/image:\/\/sound-mix-preview/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/mix-picture-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("混音与画面", "", "series")); verify(projectController.createScene())
        var scene = projectController.scenes[0].id
        verify(projectController.createShot(scene)); shotId = projectController.shots[0].id
        verify(projectController.importShotMediaAsset(shotId, "video", localVideoTimingFixture, "video_reference"))
        verify(projectController.saveSoundCue(projectController.soundCueSnapshot(""), {title: "镜头雨声", category: "ambience", sceneId: scene, shotId: shotId}))
        cueId = projectController.soundCues[0].id
        verify(soundAudioController.importRecording(cueId, localWaveFixture, "原创声音", "本人静音样例", "unknown", ""))
        tryCompare(soundAudioController, "busy", false, 10000); compare(soundAudioController.status, "completed", soundAudioController.message)
        var candidate = projectController.soundCueSnapshot(cueId).candidates[0].id
        verify(projectController.editSoundCandidate(projectController.soundCueSnapshot(cueId), candidate, {status: "accepted"}))
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        soundMixPreviewController.cancel(); tryCompare(soundMixPreviewController, "busy", false, 10000)
        soundMixPreviewController.reset(); soundAudioController.cancel(); tryCompare(soundAudioController, "busy", false, 5000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openMix() {
        control(appWindow.contentItem, "openSoundManager").clicked()
        var manager = findChild(appWindow, "soundManagerDialog"); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openSoundMix").clicked()
        var mix = findChild(appWindow, "soundMixDialog"); tryCompare(mix, "opened", true)
        control(mix.contentItem, "inspectSoundMix").clicked()
        verify(!control(mix.contentItem, "openSoundMixPreview").enabled)
        var scope = control(mix.contentItem, "mixScope")
        scope.currentIndex = scope.model.findIndex(x => x.shotId === shotId); verify(scope.currentIndex > 0); scope.activated(scope.currentIndex)
        control(mix.contentItem, "inspectSoundMix").clicked(); verify(mix.plan.ready)
        return mix
    }
    function openPicture(mix) {
        control(mix.contentItem, "openSoundMixPreview").clicked()
        var dialog = findChild(appWindow, "soundMixPreviewDialog"); tryCompare(dialog, "opened", true)
        return dialog
    }
    function confirm(dialog) {
        var video = control(dialog.contentItem, "mixPreviewVideo")
        video.currentIndex = 1; video.activated(1)
        var origin = control(dialog.contentItem, "mixPreviewOrigin"); origin.checked = true; origin.toggled()
        verify(control(dialog.contentItem, "startSoundMixPreview").enabled)
    }
    function start(dialog) { control(dialog.contentItem, "startSoundMixPreview").clicked() }
    function addSubtitle(text, language, placement, first, last) {
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text: text, language: language, speakerKind: "narration", characterId: "", delivery: {}}, false))
        var line = projectController.dialogueLines[projectController.dialogueLines.length - 1].id
        verify(dialogueAudioController.importRecording(line, localWaveFixture, "对白", "原创静音样例", "unknown", ""))
        tryCompare(dialogueAudioController, "busy", false, 10000); compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        var candidate = projectController.dialogueAudioSnapshot(line).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(line), candidate,
            {status: "accepted", shotId: shotId, placementSeconds: placement, clipEndSeconds: .2}))
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(line)))
        var track = projectController.subtitleTracks.find(x => x.language === language && x.shotId === shotId)
        var segment = track.segments.find(x => x.dialogueId === line)
        verify(projectController.saveSubtitleSegment(projectController.subtitleTrackSnapshot(track.id), segment.id,
            {text: text, startMilliseconds: first, endMilliseconds: last}, false))
        return {track: track.id, segment: segment.id, line: line, candidate: candidate}
    }
    function selectSubtitles(dialog, trackId) {
        var selector = control(dialog.contentItem, "mixPreviewSubtitles")
        selector.currentIndex = selector.model.findIndex(x => x.id === trackId); verify(selector.currentIndex > 0)
        selector.activated(selector.currentIndex)
    }
    function test_continuousOverlappingSubtitles() {
        var first = addSubtitle("<b>第一句</b>\n第二行", "中文", 0, 0, 650)
        addSubtitle("接着说第二句。", "中文", .3, 200, 750)
        addSubtitle("English stays separate", "English", 0, 0, 600)
        var mix = openMix(), dialog = openPicture(mix)
        var selector = control(dialog.contentItem, "mixPreviewSubtitles")
        compare(selector.currentIndex, 0); compare(selector.model.length, 2)
        confirm(dialog); selectSubtitles(dialog, first.track)
        compare(dialog.subtitlePlan.segments.length, 2)
        verify(control(dialog.contentItem, "mixSubtitleWarnings").text.indexOf("重叠") >= 0)
        start(dialog)
        tryVerify(() => soundMixPreviewController.activeSubtitles.length === 2, 10000)
        var text = control(dialog.contentItem, "soundMixActiveSubtitles")
        verify(text.visible); compare(text.textFormat, Text.PlainText)
        verify(text.text.indexOf("<b>第一句</b>") >= 0 && text.text.indexOf("接着说第二句") >= 0)
        verify(accessibilityTestProbe.accessibleState(text).name.indexOf("第一句") >= 0)
        waitForRendering(appWindow.contentItem)
        var viewport = control(dialog.contentItem, "mixPreviewScroll")
        var picture = control(dialog.contentItem, "soundMixPictureArea"), location = picture.mapToItem(viewport, 0, 0)
        verify(location.y >= 0 && location.y + picture.height <= viewport.height + 1,
            "播放画面未进入可视区域：" + location.y + "/" + picture.height + "/" + viewport.height)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".mix-subtitles.png").saved)
        tryCompare(soundMixPreviewController, "busy", false, 10000)
        compare(soundMixPreviewController.status, "completed", soundMixPreviewController.message)
        compare(soundMixPreviewController.report.subtitles.trackId, first.track)
        compare(soundMixPreviewController.activeSubtitles.length, 0); compare(text.text, "")
        selector.currentIndex = 0; selector.activated(0)
        verify(!soundMixPreviewController.report.playbackCompleted)
        verify(!dialog.subtitlePlan.selected)
    }
    function test_subtitleRangeWarningsAndStaleRevision() {
        var first = addSubtitle("静音仍保留的字幕", "中文", 0, 0, 650)
        addSubtitle("选区之外", "中文", .5, 650, 800)
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(first.line), first.candidate,
            {mixSettings: {gain: 1, muted: true}}))
        var mix = openMix(), full = control(mix.contentItem, "mixFullRange")
        full.checked = false; full.toggled()
        control(mix.contentItem, "mixStartSeconds").text = "0.1"; control(mix.contentItem, "mixEndSeconds").text = "0.6"
        var dialog = openPicture(mix); confirm(dialog); selectSubtitles(dialog, first.track)
        compare(dialog.subtitlePlan.segments.length, 1); compare(dialog.subtitlePlan.outsideSegments, 1)
        compare(dialog.subtitlePlan.clippedSegments, 1); compare(dialog.subtitlePlan.missingDialogueSubtitles, 1)
        verify(control(dialog.contentItem, "mixSubtitleWarnings").text.indexOf("未混入") >= 0)
        start(dialog); tryVerify(() => soundMixPreviewController.activeSubtitles.length > 0, 10000)
        verify(control(dialog.contentItem, "soundMixActiveSubtitles").text.indexOf("未混入对应录音") >= 0)
        control(dialog.contentItem, "stopSoundMixPreview").clicked()
        compare(soundMixPreviewController.activeSubtitles.length, 0)
        tryCompare(soundMixPreviewController, "busy", false, 10000)
        verify(!soundMixPreviewController.report.playbackCompleted)
        verify(projectController.saveSubtitleSegment(projectController.subtitleTrackSnapshot(first.track), first.segment,
            {text: "已修改字幕", startMilliseconds: 0, endMilliseconds: 650}, false))
        verify(dialog.stale); verify(!control(dialog.contentItem, "startSoundMixPreview").enabled)
    }
    function test_actualPictureAndExplicitRange() {
        var mix = openMix(), dialog = openPicture(mix)
        verify(!control(dialog.contentItem, "startSoundMixPreview").enabled)
        compare(soundMixPreviewController.status, "idle"); confirm(dialog); start(dialog)
        tryCompare(soundMixPreviewController, "status", "playing", 10000)
        var image = control(dialog.contentItem, "soundMixPreviewImage")
        tryCompare(image, "status", Image.Ready, 1000); compare(image.sourceSize.width, 160); compare(image.sourceSize.height, 120)
        tryVerify(() => soundMixPreviewController.positionSeconds >= .2, 800)
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".sound-mix-picture.png")
        tryCompare(soundMixPreviewController, "busy", false, 10000)
        compare(soundMixPreviewController.status, "completed", soundMixPreviewController.message)
        verify(soundMixPreviewController.report.playbackCompleted); verify(!projectController.audioIoBusy)
        dialog.close(); tryCompare(dialog, "opened", false)
        // 普通自动保存不应使已打开的共同预览窗口关闭。
        control(mix.contentItem, "inspectSoundMix").clicked()
        var full = control(mix.contentItem, "mixFullRange"); full.checked = false; full.toggled()
        control(mix.contentItem, "mixStartSeconds").text = "0.2"; control(mix.contentItem, "mixEndSeconds").text = "0.6"
        dialog = openPicture(mix); compare(dialog.firstSeconds, .2); compare(dialog.endSeconds, .6); confirm(dialog); start(dialog)
        tryCompare(soundMixPreviewController, "busy", false, 10000)
        compare(soundMixPreviewController.status, "completed", soundMixPreviewController.message)
        compare(soundMixPreviewController.report.playedFrames, 19200)
        verify(dialog.opened)
    }
    function test_cancelExitStaleAndReselect() {
        var mix = openMix(), dialog = openPicture(mix); confirm(dialog)
        var video = control(dialog.contentItem, "mixPreviewVideo"); video.activated(1)
        verify(!control(dialog.contentItem, "mixPreviewOrigin").checked)
        verify(!control(dialog.contentItem, "startSoundMixPreview").enabled)
        confirm(dialog); start(dialog); keyClick(Qt.Key_Escape)
        tryCompare(dialog, "opened", false); tryCompare(soundMixPreviewController, "busy", false, 10000)
        verify(!soundMixPreviewController.frameAvailable)
        control(mix.contentItem, "inspectSoundMix").clicked(); dialog = openPicture(mix); confirm(dialog); start(dialog)
        appWindow.close(); verify(appWindow.visible); tryCompare(soundMixPreviewController, "busy", false, 10000)
        verify(!projectController.audioIoBusy)
        dialog.close(); tryCompare(dialog, "opened", false)
        control(mix.contentItem, "inspectSoundMix").clicked(); dialog = openPicture(mix); confirm(dialog)
        verify(projectController.saveSoundCue(projectController.soundCueSnapshot(cueId), {gain: 0.2}))
        verify(dialog.stale); verify(!control(dialog.contentItem, "startSoundMixPreview").enabled)
        verify(!soundMixPreviewController.frameAvailable)
    }
    function test_smallWindowKeyboardAndNames() {
        addSubtitle("键盘选择字幕", "中文", 0, 0, 650)
        var dialog = openPicture(openMix()); confirm(dialog)
        for (var name of ["mixPreviewVideo", "mixPreviewOrigin", "mixPreviewSubtitles", "startSoundMixPreview", "closeSoundMixPreview"]) {
            var state = accessibilityTestProbe.accessibleState(control(dialog.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name)
        }
        verify(accessibilityTestProbe.accessibleState(control(dialog.contentItem, "soundMixPreviewImage")).name.length > 0)
        appWindow.width = 680; appWindow.height = 560; wait(100)
        var button = control(dialog.contentItem, "closeSoundMixPreview"); button.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(button, "activeFocus", true)
        var point = button.mapToItem(dialog.contentItem, 0, 0)
        verify(point.y >= 0 && point.y + button.height <= dialog.contentItem.height)
        keyClick(Qt.Key_Backtab); verify(!button.activeFocus)
        var selector = control(dialog.contentItem, "mixPreviewSubtitles")
        selector.forceActiveFocus(Qt.TabFocusReason); keyClick(Qt.Key_Down)
        compare(selector.currentIndex, 1); verify(dialog.subtitlePlan.selected)
        start(dialog); tryVerify(() => soundMixPreviewController.activeSubtitles.length > 0, 10000)
        waitForRendering(appWindow.contentItem)
        var viewport = control(dialog.contentItem, "mixPreviewScroll"), picture = control(dialog.contentItem, "soundMixPictureArea")
        var location = picture.mapToItem(viewport, 0, 0)
        verify(location.y >= 0 && location.y + picture.height <= viewport.height + 1,
            "小窗口播放画面不可见：" + location.y + "/" + picture.height + "/" + viewport.height)
        control(dialog.contentItem, "stopSoundMixPreview").clicked()
        compare(soundMixPreviewController.activeSubtitles.length, 0)
    }
}
