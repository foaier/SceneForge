import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SoundCueWorkflow"
    when: windowShown
    property var appWindow: null
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 900 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function edit(field, text) { field.remove(0, field.length); field.insert(0, text); field.textEdited() }
    function init() {
        failOnWarning(/file:.*(Sound|AudioCandidate).*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/sound-cues-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("声音设计", "", "series"))
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        soundAudioController.cancel(); tryCompare(soundAudioController, "busy", false, 5000)
        if (appWindow) appWindow.destroy()
        appWindow = null; projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openManager() {
        control(appWindow.contentItem, "openSoundManager").clicked()
        var manager = findChild(appWindow, "soundManagerDialog"); tryCompare(manager, "opened", true)
        return manager
    }
    function saveCue(manager) {
        edit(control(manager.contentItem, "soundTitle"), "夜晚的雨声")
        edit(control(manager.contentItem, "soundMood"), "平静、稀疏")
        control(manager.contentItem, "saveSoundCue").clicked(); compare(manager.localError, "")
        verify(manager.cueId.length > 0)
    }
    function importAudio(manager) {
        control(manager.contentItem, "openSoundCandidates").clicked()
        var candidate = findChild(appWindow, "soundCandidateDialog"); tryCompare(candidate, "opened", true)
        candidate.recordingFile = localWaveFixture
        edit(control(candidate.contentItem, "recordingTitle"), "测试静音素材")
        edit(control(candidate.contentItem, "recordingSource"), "本人制作")
        control(candidate.contentItem, "importDialogueRecording").clicked()
        tryCompare(soundAudioController, "busy", false, 5000)
        compare(soundAudioController.status, "completed", soundAudioController.message)
        tryVerify(() => candidate.candidates.length === 1)
        return candidate
    }
    function test_editImportMixAndRemove() {
        var manager = openManager(); saveCue(manager)
        var candidate = importAudio(manager)
        edit(control(candidate.contentItem, "audioClipStart"), "0.1")
        edit(control(candidate.contentItem, "audioClipEnd"), "0.6")
        control(candidate.contentItem, "acceptDialogueAudio").clicked()
        compare(candidate.localError, ""); compare(candidate.selected.status, "accepted")
        compare(candidate.selected.firstFrame, 1600); compare(candidate.selected.endFrame, 9600)
        control(candidate.contentItem, "previewDialogueAudio").clicked()
        tryCompare(soundAudioController, "busy", false, 5000); compare(soundAudioController.status, "completed", soundAudioController.message)
        candidate.close(); tryCompare(candidate, "visible", false)
        // 候选已变，管理窗口须显式刷新后才能再次修改条目。
        control(manager.contentItem, "refreshSoundCue").clicked()
        control(manager.contentItem, "openSoundMix").clicked()
        var mix = findChild(appWindow, "soundMixDialog"); tryCompare(mix, "opened", true)
        control(mix.contentItem, "inspectSoundMix").clicked(); verify(mix.plan.ready)
        control(mix.contentItem, "previewSoundMix").clicked()
        tryCompare(soundAudioController, "busy", false, 5000); compare(soundAudioController.status, "completed", soundAudioController.message)
        verify(soundAudioController.mixReport.silent)
        waitForRendering(appWindow.contentItem); grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".sound-mix.png")
        mix.close(); tryCompare(mix, "visible", false)
        control(manager.contentItem, "removeSoundCue").clicked()
        var removal = findChild(appWindow, "removeSoundConfirmation"); tryCompare(removal, "opened", true); removal.accept()
        compare(projectController.soundCues.length, 0)
    }
    function test_invalidAndStalePreserveDraft() {
        var manager = openManager(); saveCue(manager)
        edit(control(manager.contentItem, "soundGain"), "bad")
        control(manager.contentItem, "saveSoundCue").clicked()
        verify(manager.localError.length > 0 && manager.dirty)
        edit(control(manager.contentItem, "soundGain"), "0.5")
        verify(projectController.saveSoundCue(projectController.soundCueSnapshot(manager.cueId), {title: "外部修改"}))
        control(manager.contentItem, "saveSoundCue").clicked(); verify(manager.localError.indexOf("已变化") >= 0)
        compare(control(manager.contentItem, "soundGain").text, "0.5")
        control(manager.contentItem, "refreshSoundCue").clicked(); compare(control(manager.contentItem, "soundTitle").text, "外部修改")
        compare(manager.dirty, false)
    }
    function test_pendingPlacementAndCloseCancels() {
        var manager = openManager(); saveCue(manager)
        control(manager.contentItem, "openSoundMix").clicked()
        var mix = findChild(appWindow, "soundMixDialog"); tryCompare(mix, "opened", true)
        control(mix.contentItem, "inspectSoundMix").clicked(); verify(!mix.plan.ready)
        verify(!control(mix.contentItem, "previewSoundMix").enabled)
        mix.close(); tryCompare(mix, "visible", false)
        verify(soundAudioController.importRecording(manager.cueId, localWaveFixture, "退出测试", "本人", "unknown", ""))
        verify(projectController.audioIoBusy); appWindow.close(); verify(appWindow.visible)
        tryCompare(soundAudioController, "busy", false, 5000); compare(soundAudioController.status, "cancelled")
        compare(projectController.soundCueSnapshot(manager.cueId).candidates.length, 0)
    }
    function test_keyboardAndAccessibility() {
        var manager = openManager(); saveCue(manager)
        for (var name of ["soundTitle", "soundCategory", "soundLanguage", "soundScene", "soundShot", "soundPosition", "soundGain", "soundMood"]) {
            var state = accessibilityTestProbe.accessibleState(control(manager.contentItem, name))
            verify(state.name.length > 0 && state.focusable, name + " 缺少可访问名称或焦点")
        }
        appWindow.width = 820; appWindow.height = 660
        var target = control(manager.contentItem, "soundTitle")
        for (var index = 0; index < 40 && !target.activeFocus; ++index) keyClick(Qt.Key_Tab)
        verify(target.activeFocus)
        target = control(manager.contentItem, "soundMood"); target.forceActiveFocus(Qt.TabFocusReason); wait(100)
        var scroll = control(manager.contentItem, "soundEditorScroll"), point = target.mapToItem(scroll, 0, 0)
        verify(point.y >= -1 && point.y + target.height <= scroll.height + 1, "声音编辑焦点被裁剪")
        keyClick(Qt.Key_Escape); tryCompare(manager, "visible", false)
    }
    function test_mixTimeRangeAndReportInvalidation() {
        var manager = openManager(); saveCue(manager)
        var candidate = importAudio(manager)
        control(candidate.contentItem, "acceptDialogueAudio").clicked()
        candidate.close(); tryCompare(candidate, "visible", false)
        control(manager.contentItem, "openSoundMix").clicked()
        var mix = findChild(appWindow, "soundMixDialog"); tryCompare(mix, "opened", true)
        control(mix.contentItem, "inspectSoundMix").clicked(); verify(mix.plan.ready)
        var full = control(mix.contentItem, "mixFullRange"); full.checked = false; full.toggled()
        var start = control(mix.contentItem, "mixStartSeconds"), end = control(mix.contentItem, "mixEndSeconds")
        edit(start, "0.1"); edit(end, "0.4")
        control(mix.contentItem, "previewSoundMix").clicked()
        tryCompare(soundAudioController, "busy", false, 10000)
        compare(soundAudioController.status, "completed", soundAudioController.message)
        compare(soundAudioController.mixReport.rangeStartMilliseconds, 100)
        compare(soundAudioController.mixReport.rangeEndMilliseconds, 400)
        compare(soundAudioController.mixReport.durationMilliseconds, 300)
        verify(soundAudioController.mixReport.playbackCompleted)
        edit(end, "bad"); compare(Object.keys(soundAudioController.mixReport).length, 0)
        control(mix.contentItem, "previewSoundMix").clicked(); verify(mix.localError.length > 0 && !soundAudioController.busy)
        compare(end.text, "bad")
        appWindow.width = 680; appWindow.height = 560
        for (var field of [start, end, full]) {
            var state = accessibilityTestProbe.accessibleState(field)
            verify(state.name.length > 0 && state.focusable)
        }
        end.forceActiveFocus(Qt.TabFocusReason); tryCompare(end, "activeFocus", true); wait(100)
        var scroll = control(mix.contentItem, "soundMixScroll"), point = end.mapToItem(scroll, 0, 0)
        verify(point.y >= -1 && point.y + end.height <= scroll.height + 1, "区间输入焦点被裁剪")
    }
    function test_longMixTailAndClosingWaits() {
        var manager = openManager(); saveCue(manager)
        verify(soundAudioController.importRecording(manager.cueId, longWaveFixture, "长素材", "原创静音", "unknown", ""))
        tryCompare(soundAudioController, "busy", false, 10000); compare(soundAudioController.status, "completed", soundAudioController.message)
        var snapshot = projectController.soundCueSnapshot(manager.cueId)
        verify(projectController.editSoundCandidate(snapshot, snapshot.candidates[0].id, {status: "accepted"}))
        control(manager.contentItem, "openSoundMix").clicked()
        var mix = findChild(appWindow, "soundMixDialog"); tryCompare(mix, "opened", true)
        control(mix.contentItem, "inspectSoundMix").clicked(); verify(mix.plan.ready && mix.plan.fullPreviewAvailable)
        compare(mix.plan.durationMilliseconds, 1100000)
        var full = control(mix.contentItem, "mixFullRange"); full.checked = false; full.toggled()
        edit(control(mix.contentItem, "mixStartSeconds"), "1099.5")
        edit(control(mix.contentItem, "mixEndSeconds"), "1099.8")
        control(mix.contentItem, "previewSoundMix").clicked(); tryCompare(soundAudioController, "busy", false, 10000)
        compare(soundAudioController.status, "completed", soundAudioController.message)
        compare(soundAudioController.mixReport.rangeStartMilliseconds, 1099500)
        compare(soundAudioController.mixReport.durationMilliseconds, 300)
        waitForRendering(appWindow.contentItem); grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".sound-mix-range.png")
        edit(control(mix.contentItem, "mixStartSeconds"), "0")
        edit(control(mix.contentItem, "mixEndSeconds"), "2")
        control(mix.contentItem, "previewSoundMix").clicked(); tryCompare(soundAudioController, "status", "playing", 10000)
        verify(projectController.audioIoBusy && !soundAudioController.mixReport.playbackCompleted)
        appWindow.close(); verify(appWindow.visible)
        tryCompare(soundAudioController, "busy", false, 10000); compare(soundAudioController.status, "cancelled")
        verify(!projectController.audioIoBusy && !soundAudioController.mixReport.playbackCompleted)
    }
}
