import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceSubtitlePresentationWorkflow"
    when: windowShown
    property var appWindow: null
    property var manager: null
    property string firstBinding: ""
    property string secondBinding: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 800; height: 680 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        verify(projectController.setLibraryRoot(documentExportDirectory + "/subtitle-presentation-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("字幕显示排序", "", "series"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text:"<隐藏与排序字幕>", language:"中文", speakerKind:"narration", characterId:"", delivery:{}}, false))
        var line = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(line, localWaveFixture, "配音", "原创静音样例", "authorized", "自有样例"))
        tryCompare(dialogueAudioController, "busy", false, 10000); compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        var candidate = projectController.dialogueAudioSnapshot(line).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(line), candidate, {status:"accepted"}))
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(line)))
        var version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "字幕版本", "中文", 25, 1, 1920, 1080)
        verify(version.length > 0, projectController.errorMessage)
        var snapshot = projectController.editSequenceSnapshot(version)
        verify(sequenceSourceController.add(snapshot, snapshot.sequence.audioTracks[0].id, "dialogue:" + line + ":" + candidate, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        var track = projectController.subtitleTracks[0]
        for (var i = 0; i < 2; ++i)
            verify(projectController.bindEditSequenceSubtitles(projectController.editSequenceSnapshot(version), "", track.id, 0, track.segments[0].endMilliseconds, 0))
        snapshot = projectController.editSequenceSnapshot(version)
        firstBinding = snapshot.sequence.subtitleBindings[0].id; secondBinding = snapshot.sequence.subtitleBindings[1].id
        appWindow = mainComponent.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
        control(appWindow.contentItem, "openSequenceManager").clicked()
        manager = findChild(appWindow, "sequenceManagerDialog"); tryCompare(manager, "opened", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 10000)
        if (appWindow) appWindow.destroy()
        appWindow = null; manager = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function editor() {
        control(manager.contentItem, "openSequenceSubtitles").clicked()
        var dialog = findChild(appWindow, "sequenceSubtitleDialog"); tryCompare(dialog, "opened", true)
        var binding = control(dialog.contentItem, "sequenceSubtitleBinding"); binding.currentIndex = 1; binding.activated(1)
        return dialog
    }
    function test_groupedBindingDisclosesIndependentVersions() {
        verify(projectController.saveEditSequenceGroup(manager.baseline, "", {name:"字幕单元 <原文>", kind:"custom", sourceId:"", memberIds:[firstBinding]}, true))
        manager.refresh()
        var copy = projectController.copyEditSequence(manager.baseline, "字幕独立副本"); verify(copy.length > 0)
        var before = JSON.stringify(projectController.editSequenceSnapshot(copy).sequence)
        manager.refresh(); var dialog = editor(), label = control(dialog.contentItem, "subtitleGroupImpact")
        verify(label.visible); compare(label.textFormat, Text.PlainText)
        verify(label.text.indexOf("字幕版本") >= 0); verify(label.text.indexOf("字幕独立副本") >= 0)
        verify(label.text.indexOf("字幕单元 <原文>") >= 0)
        dialog.changePresentation(false, 1)
        compare(dialog.selectedBinding().id, firstBinding); compare(dialog.selectedBinding().visible, false)
        verify(label.text.indexOf("字幕独立副本") >= 0)
        compare(JSON.stringify(projectController.editSequenceSnapshot(copy).sequence), before)
        var choice = control(dialog.contentItem, "sequenceSubtitleBinding"); choice.currentIndex = 1; choice.activated(1)
        compare(dialog.selectedBinding().id, secondBinding); verify(!label.visible)
        choice.currentIndex = 0; choice.activated(0); verify(!label.visible)
    }
    function test_keyboardOrganizationPreservesUnconfirmedDraft() {
        var dialog = editor(), visibility = control(dialog.contentItem, "sequenceSubtitleVisible")
        var sourceIn = control(dialog.contentItem, "sequenceSubtitleIn"); sourceIn.text = "17"
        visibility.forceActiveFocus(); keyClick(Qt.Key_Space)
        compare(dialog.stale, false); compare(dialog.selectedBinding().visible, false)
        compare(sourceIn.text, "17"); compare(dialog.selectedBinding().sourceInMilliseconds, 0)
        compare(dialog.info.selection.hiddenBindings, 1)
        var down = control(dialog.contentItem, "moveSequenceSubtitleDown")
        down.forceActiveFocus(); keyClick(Qt.Key_Space)
        compare(dialog.selectedBinding().id, firstBinding)
        compare(control(dialog.contentItem, "sequenceSubtitleBinding").currentIndex, 2)
        compare(down.enabled, false); compare(sourceIn.text, "17")
        for (var name of ["sequenceSubtitleVisible", "moveSequenceSubtitleUp"]) {
            var item = control(dialog.contentItem, name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            tryVerify(function() { var point = item.mapToItem(dialog.contentItem, 0, 0); return point.y >= 0 && point.y + item.height <= dialog.contentItem.height })
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".subtitle-presentation.png").saved)
        dialog.close(); tryCompare(dialog, "visible", false)
        control(manager.contentItem, "undoSequence").clicked()
        compare(manager.sequence.subtitleBindings[0].id, firstBinding); compare(manager.sequence.subtitleBindings[0].visible, false)
        control(manager.contentItem, "undoSequence").clicked()
        verify(manager.sequence.subtitleBindings[0].visible !== false)
        compare(manager.sequence.subtitleBindings[0].sourceInMilliseconds, 0)
    }
    function preview(expectedIds) {
        control(manager.contentItem, "openSequencePreview").clicked()
        var dialog = findChild(appWindow, "sequencePreviewDialog"); tryCompare(dialog, "opened", true)
        compare(dialog.previewPlan.subtitles.segments.length, expectedIds.length)
        control(dialog.footer, "startSequencePreview").clicked()
        tryCompare(sequencePreviewController, "status", "playing", 30000)
        sequencePreviewController.pause(true)
        tryCompare(sequencePreviewController, "status", "paused", 5000)
        compare(sequencePreviewController.activeSubtitles.length, expectedIds.length)
        for (var i = 0; i < expectedIds.length; ++i) compare(sequencePreviewController.activeSubtitles[i].bindingId, expectedIds[i])
        var overlay = control(dialog.contentItem, "sequenceActiveSubtitles")
        var captions = overlay.children.filter(function(child) { return child.modelData !== undefined })
        compare(captions.length, expectedIds.length)
        for (i = 0; i < expectedIds.length; ++i) { compare(captions[i].modelData.bindingId, expectedIds[i]); verify(captions[i].visible) }
        control(dialog.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000)
        dialog.close(); tryCompare(dialog, "visible", false)
    }
    function test_actualPreviewOrderAndHiddenSubtitles() {
        verify(projectController.changeEditSequenceSubtitlePresentation(manager.baseline, secondBinding, true, -1)); manager.refresh()
        preview([secondBinding, firstBinding])
        verify(projectController.changeEditSequenceSubtitlePresentation(manager.baseline, secondBinding, false, 0)); manager.refresh()
        preview([firstBinding])
        verify(projectController.changeEditSequenceSubtitlePresentation(manager.baseline, firstBinding, false, 0)); manager.refresh()
        preview([])
        verify(projectController.changeEditSequenceSubtitlePresentation(manager.baseline, firstBinding, true, 0)); manager.refresh()
        preview([firstBinding])
    }
    function test_staleDraftAndSourceChangesAreNotConfirmed() {
        var dialog = editor()
        verify(projectController.changeEditSequenceSubtitlePresentation(manager.baseline, firstBinding, false, 0))
        compare(dialog.stale, true)
        verify(!control(dialog.contentItem, "sequenceSubtitleVisible").enabled)
        dialog.changePresentation(true, 0)
        verify(dialog.localError.length > 0)
        compare(projectController.editSequenceSnapshot(manager.selectedVersion).sequence.subtitleBindings[0].visible, false)
        dialog.close(); tryCompare(dialog, "visible", false); manager.refresh()
        var track = projectController.subtitleTracks[0], segment = track.segments[0]
        verify(projectController.saveSubtitleSegment(projectController.subtitleTrackSnapshot(track.id), segment.id,
            {text:"新的字幕修订", startMilliseconds:segment.startMilliseconds, endMilliseconds:segment.endMilliseconds}, false))
        manager.refresh(); verify(projectController.changeEditSequenceSubtitlePresentation(manager.baseline, firstBinding, true, 0)); manager.refresh()
        var selection = projectController.editSequenceSubtitleInfo(manager.baseline).selection
        compare(selection.staleBindings, 2); compare(selection.segments.length, 0)
    }
}
