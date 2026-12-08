import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceGroupsWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string sceneId: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1100; height: 850 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function videoContents() {
        // 不同 JSON 版本会显式补出零值字段；只比较实际片段内容。
        var tracks = JSON.parse(JSON.stringify(snapshot().sequence.videoTracks))
        for (var track of tracks) for (var clip of track.clips) { if (!clip.timelineFrames) delete clip.timelineFrames; if (!clip.timing) delete clip.timing }
        return JSON.stringify(tracks)
    }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/groups-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("分组与复用", "", "series"))
        verify(projectController.createScene()); sceneId = projectController.scenes[0].id
        verify(projectController.createShot(sceneId)); var shot = projectController.shots[0].id
        verify(projectController.importShotMediaAsset(shot, "video", localRec709VideoFixture, "video_candidate"))
        verify(projectController.importShotMediaAsset(shot, "audio", localWaveFixture, "audio_other"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        if (!sequenceProbeAvailable) skip("本机未配置实际媒体探测工作进程")
        for (var type of ["video", "audio"]) {
            var s = snapshot(), choices = sequenceSourceController.choices(s, type)
            var track = type === "video" ? s.sequence.videoTracks[0] : s.sequence.audioTracks[0]
            verify(sequenceSourceController.add(s, track.id, choices[0].key, 0, 0))
            tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        }
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function manager() { var m = findChild(appWindow, "sequenceManagerDialog"); m.showManager(version); tryCompare(m, "opened", true); return m }
    function groups(m) {
        control(m.contentItem, "openSequenceGroups").clicked()
        var d = findChild(appWindow, "sequenceGroupsDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function edit(field, value) { field.text = value; field.textEdited() }
    function save(d) {
        control(d.contentItem, "confirmSequenceGroupScope").checked = true
        control(d.contentItem, "saveSequenceGroup").clicked(); compare(d.localError, ""); verify(!d.stale)
    }
    function create(d) {
        edit(control(d.contentItem, "sequenceGroupName"), "窗口对话 <unit>")
        var kind = control(d.contentItem, "sequenceGroupKind"); kind.currentIndex = 2; kind.activated(2)
        var source = control(d.contentItem, "sequenceGroupSource"); source.currentIndex = 1; source.activated(1)
        control(d.contentItem, "selectRelatedGroupMembers").clicked(); compare(d.selectedMembers.length, 1)
        control(d.contentItem, "selectAllGroupMembers").clicked(); compare(d.selectedMembers.length, 2)
        save(d); compare(snapshot().sequence.groups.length, 1)
        compare(d.selectedGroup.id, snapshot().sequence.groups[0].id)
        compare(control(d.contentItem, "sequenceGroupName").text, "窗口对话 <unit>")
        return snapshot().sequence.groups[0].id
    }
    function test_groupReuseUndoAndActualPreview() {
        var m = manager(), d = groups(m), beforeVideo = videoContents()
        var id = create(d), original = JSON.stringify(snapshot().sequence)
        compare(videoContents(), beforeVideo)
        d.close(); var copied = projectController.copyEditSequence(snapshot(), "改编版"); verify(copied.length > 0)
        version = copied; m.refresh(version); d = groups(m)
        var choice = control(d.contentItem, "sequenceGroupChoice"); choice.currentIndex = 1; choice.activated(1)
        compare(d.selectedGroup.uses.length, 2)
        var frame = control(d.contentItem, "sequenceReuseFrame"); frame.text = "50"
        control(d.contentItem, "previewSequenceReuse").clicked(); verify(d.reusePreview.ready, d.reusePreview.error)
        var differences = control(d.contentItem, "sequenceReuseDifferences")
        verify(differences.count > 0); differences.forceActiveFocus(); tryCompare(differences, "activeFocus", true)
        keyClick(Qt.Key_Down); verify(differences.currentIndex >= 0)
        control(d.contentItem, "confirmSequenceReuse").checked = true
        frame.text = "75"; verify(!d.reusePreview.ready); verify(!control(d.contentItem, "applySequenceReuse").enabled)
        frame.text = "50"; control(d.contentItem, "previewSequenceReuse").clicked()
        control(d.contentItem, "confirmSequenceReuse").checked = true; control(d.contentItem, "applySequenceReuse").clicked()
        compare(d.localError, ""); compare(snapshot().sequence.groups.length, 2)
        var s = snapshot().sequence
        compare(s.videoTracks.length, 2); compare(s.videoTracks[1].clips[0].startFrame, 50)
        compare(s.audioTracks[1].clips[0].startSample, 96000)
        compare(JSON.stringify(projectController.editSequenceSnapshot(projectController.editSequences[0].versionId).sequence), original)
        d.close(); control(m.contentItem, "undoSequence").clicked(); compare(snapshot().sequence.groups.length, 1)
        control(m.contentItem, "redoSequence").clicked(); compare(snapshot().sequence.groups.length, 2)
        // 从真实复制后的第二段播放，证明复用已进入正式媒体链路。
        if (sequencePlaybackAvailable) {
            var preview = findChild(appWindow, "sequencePreviewDialog"); preview.showPreview(snapshot(), 50); tryCompare(preview, "opened", true)
            verify(preview.previewPlan.ready, preview.previewPlan.error)
            control(preview.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
            compare(sequencePreviewController.status, "completed", sequencePreviewController.message); preview.close()
        }
        d = groups(m); choice = control(d.contentItem, "sequenceGroupChoice"); choice.currentIndex = 1; choice.activated(1)
        control(d.contentItem, "removeSequenceGroup").clicked(); var removal = findChild(appWindow, "removeSequenceGroupDialog")
        tryCompare(removal, "opened", true); keyClick(Qt.Key_Escape); tryCompare(removal, "visible", false)
        compare(snapshot().sequence.groups.length, 2)
        control(d.contentItem, "removeSequenceGroup").clicked(); tryCompare(removal, "opened", true)
        var media = JSON.stringify(snapshot().sequence.videoTracks)
        control(removal.footer, "confirmRemoveSequenceGroup").clicked(); compare(snapshot().sequence.groups.length, 1)
        compare(JSON.stringify(snapshot().sequence.videoTracks), media)
        d.close(); control(m.contentItem, "undoSequence").clicked(); compare(snapshot().sequence.groups[0].id, id)
    }
    function test_staleAndKeyboard() {
        appWindow.width = 800; appWindow.height = 620
        var m = manager(), d = groups(m); create(d)
        var choice = control(d.contentItem, "sequenceGroupChoice"); choice.currentIndex = 1; choice.activated(1)
        for (var name of ["sequenceGroupName", "sequenceGroupKind", "sequenceGroupSource", "confirmSequenceGroupScope", "sequenceReuseFrame", "previewSequenceReuse", "refreshSequenceGroups"]) {
            var item = control(d.contentItem, name) || control(d.footer, name)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true); wait(30)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            var point = item.mapToItem(appWindow.contentItem, 0, 0)
            verify(point.y >= 0 && point.y + item.height <= appWindow.height, name + "未滚入可见范围")
        }
        control(d.contentItem, "sequenceGroupName").forceActiveFocus(); wait(30); waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-groups.png").saved)
        edit(control(d.contentItem, "sequenceGroupName"), "未保存的分组")
        verify(projectController.renameEditSequence(snapshot(), "改过的版本")); verify(d.stale)
        verify(!control(d.contentItem, "saveSequenceGroup").enabled)
        compare(control(d.contentItem, "sequenceGroupName").text, "未保存的分组")
        control(d.footer, "refreshSequenceGroups").clicked(); verify(!d.stale)
        compare(control(d.contentItem, "sequenceGroupName").text, "窗口对话 <unit>")
        keyClick(Qt.Key_Escape); tryCompare(d, "visible", false)
    }
    function test_crossEpisodeLanguageReuseAndActualPreview() {
        if (!sequencePlaybackAvailable) skip("本机未配置实际序列播放工作进程")
        var sourceEpisode = projectController.currentEpisodeId, sourceVersion = version
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text:"<原集中文旁白>", language:"中文", speakerKind:"narration", characterId:"", delivery:{}}, false))
        var line = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(line, localWaveFixture, "原集录音", "原创静音样例", "authorized", "自有样例"))
        tryCompare(dialogueAudioController, "busy", false, 15000); compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        var candidate = projectController.dialogueAudioSnapshot(line).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(line), candidate, {status:"accepted"}))
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(line)))
        var originalTrack = projectController.subtitleTracks[0], duration = originalTrack.segments[0].endMilliseconds
        verify(sequenceSourceController.add(snapshot(), snapshot().sequence.audioTracks[0].id, "dialogue:" + line + ":" + candidate, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        verify(projectController.bindEditSequenceSubtitles(snapshot(), "", originalTrack.id, 0, duration, 0))
        var members = projectController.editSequenceGroups(snapshot()).members.map(function(item) { return item.id })
        compare(members.length, 4)
        verify(projectController.saveEditSequenceGroup(snapshot(), "", {name:"片头跨集复用",kind:"custom",sourceId:"",memberIds:members}, true))
        var original = JSON.stringify(snapshot().sequence), sourceGroup = snapshot().sequence.groups[0].id
        verify(projectController.createEpisode("第二集 · 英文交付")); var targetEpisode = projectController.currentEpisodeId
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "英文剪辑", "English", 30000, 1001, 320, 180)
        verify(version.length > 0, projectController.errorMessage)
        var m = manager(), d = groups(m), reuse = control(d.contentItem, "sequenceReuseChoice")
        compare(reuse.count, 1); compare(reuse.model[0].versionId, sourceVersion); compare(reuse.model[0].language, "中文")
        var frame = control(d.contentItem, "sequenceReuseFrame"); frame.text = "30"
        control(d.contentItem, "previewSequenceReuse").clicked(); verify(d.reusePreview.ready, d.reusePreview.error)
        verify(d.reusePreview.notices.join("\n").indexOf("不自动翻译") >= 0)
        verify(d.reusePreview.notices.join("\n").indexOf("第二集") >= 0)
        verify(!control(d.contentItem, "applySequenceReuse").enabled)
        control(d.contentItem, "confirmSequenceReuse").checked = true
        frame.text = "31"; verify(!control(d.contentItem, "applySequenceReuse").enabled)
        frame.text = "30"; control(d.contentItem, "previewSequenceReuse").clicked()
        control(d.contentItem, "confirmSequenceReuse").checked = true; control(d.contentItem, "applySequenceReuse").clicked()
        compare(d.localError, ""); compare(snapshot().sequence.groups.length, 1)
        var reused = snapshot().sequence, link = reused.subtitleBindings[0]
        compare(reused.episodeId, targetEpisode); compare(reused.language, "English")
        compare(link.origin.episodeId, sourceEpisode); compare(link.origin.language, "中文"); compare(link.trackId, originalTrack.id)
        compare(projectController.editSequenceSubtitleInfo(snapshot()).selection.staleBindings, 1)
        var groupChoice = control(d.contentItem, "sequenceGroupChoice"); groupChoice.currentIndex = 1; groupChoice.activated(1)
        compare(d.selectedGroup.uses.length, 2)
        verify(d.selectedGroup.uses.some(function(use) { return use.episodeId === sourceEpisode && use.language === "中文" }))
        d.close(); tryCompare(d, "visible", false)
        control(m.contentItem, "openSequenceSubtitles").clicked()
        var subtitles = findChild(appWindow, "sequenceSubtitleDialog"); tryCompare(subtitles, "opened", true)
        compare(control(subtitles.contentItem, "sequenceSubtitleTrack").count, 0)
        var binding = control(subtitles.contentItem, "sequenceSubtitleBinding"); binding.currentIndex = 1; binding.activated(1)
        compare(control(subtitles.contentItem, "sequenceSubtitleTrack").count, 1)
        compare(subtitles.trackChoices[0].id, originalTrack.id); compare(subtitles.trackChoices[0].language, "中文")
        verify(subtitles.trackChoices[0].externalSource)
        for (var name of ["sequenceSubtitleTrack", "sequenceSubtitleStart"]) {
            var item = control(subtitles.contentItem, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0)
        }
        control(subtitles.footer, "saveSequenceSubtitleBinding").clicked(); tryCompare(subtitles, "visible", false)
        var selected = projectController.editSequenceSubtitleInfo(snapshot()).selection
        compare(selected.staleBindings, 0); compare(selected.segments[0].text, "<原集中文旁白>"); compare(selected.segments[0].sourceLanguage, "中文")
        var preview = findChild(appWindow, "sequencePreviewDialog"); preview.showPreview(snapshot(), 30); tryCompare(preview, "opened", true)
        verify(preview.previewPlan.ready, preview.previewPlan.error)
        control(preview.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "status", "playing", 30000)
        tryVerify(function() { return sequencePreviewController.activeSubtitles.length === 1 }, 5000)
        sequencePreviewController.pause(true); compare(sequencePreviewController.activeSubtitles[0].text, "<原集中文旁白>")
        tryCompare(sequencePreviewController, "frameAvailable", true, 5000)
        var picture = control(preview.contentItem, "sequencePreviewImage")
        verify(sequencePreviewController.seekFrame(30)); tryCompare(sequencePreviewController, "positionFrame", 30, 5000)
        tryCompare(picture, "status", Image.Ready); waitForRendering(appWindow.contentItem)
        // 对实际窗口取样，避免 Quick Test 在高 DPI 下裁到画面上方的输入框。
        function displayedPixel() {
            var point = picture.mapToItem(appWindow.contentItem, picture.width / 2, picture.height / 2)
            return accessibilityTestProbe.windowPixel(appWindow, point.x, point.y)
        }
        var firstPixel = displayedPixel()
        verify(firstPixel.valid); verify(firstPixel.red <= 3, "源首帧应为黑色，实际像素：" + JSON.stringify(firstPixel))
        verify(sequencePreviewController.seekFrame(45)); tryCompare(sequencePreviewController, "positionFrame", 45, 5000)
        // 源帧 12 的暗灰经 BT.1886 显示转换后约为 3/255；末帧约为 15/255。
        // 同时核对中间帧、末帧及倒回，避免把任意一次非黑显示当作正确定位。
        tryVerify(function() {
            var later = displayedPixel()
            return later.valid && later.red >= 1 && later.red <= 5 && later.red === later.green && later.red === later.blue
        }, 5000)
        var middlePixel = displayedPixel()
        compare(sequencePreviewController.activeSubtitles[0].text, "<原集中文旁白>")
        verify(sequencePreviewController.seekFrame(59)); tryCompare(sequencePreviewController, "positionFrame", 59, 5000)
        tryVerify(function() {
            var later = displayedPixel()
            return later.valid && later.red >= 12 && later.red <= 19 && later.red > middlePixel.red + 5
                && later.red === later.green && later.red === later.blue
        }, 5000)
        compare(sequencePreviewController.activeSubtitles.length, 0) // 800 毫秒录音对应字幕已结束。
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".cross-reuse-preview.png").saved)
        verify(sequencePreviewController.seekFrame(30)); tryCompare(sequencePreviewController, "positionFrame", 30, 5000)
        tryVerify(function() { var pixel = displayedPixel(); return pixel.valid && pixel.red <= 3 }, 5000)
        compare(sequencePreviewController.activeSubtitles[0].text, "<原集中文旁白>")
        control(preview.footer, "stopSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 15000)
        preview.close(); m.close(); tryCompare(m, "visible", false)
        verify(projectController.selectEpisode(sourceEpisode))
        compare(JSON.stringify(projectController.editSequenceSnapshot(sourceVersion).sequence), original)
        verify(projectController.selectEpisode(targetEpisode)); m = manager()
        control(m.contentItem, "undoSequence").clicked(); compare(projectController.editSequenceSubtitleInfo(snapshot()).selection.staleBindings, 1)
        control(m.contentItem, "undoSequence").clicked(); compare(snapshot().sequence.subtitleBindings.length, 0)
        control(m.contentItem, "redoSequence").clicked(); compare(snapshot().sequence.subtitleBindings[0].origin.episodeId, sourceEpisode)
    }
    function test_memberDeletionAndMissingSource() {
        var m = manager(), d = groups(m), id = create(d); d.close()
        var clip = snapshot().sequence.videoTracks[0].clips[0].id
        verify(projectController.removeEditSequenceClip(snapshot(), clip, true))
        compare(snapshot().sequence.groups[0].memberIds.length, 1)
        verify(projectController.undoEditSequence(snapshot())); compare(snapshot().sequence.groups[0].memberIds.length, 2)
        verify(projectController.removeScene(sceneId)); m.refresh(version); d = groups(m)
        var choice = control(d.contentItem, "sequenceGroupChoice"); choice.currentIndex = 1; choice.activated(1)
        compare(d.selectedGroup.id, id); compare(d.selectedGroup.sourceLabel, "原来源已缺失")
        save(d); compare(snapshot().sequence.groups[0].sourceId, sceneId)
    }
}
