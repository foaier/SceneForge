import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceOriginsWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1100; height: 850 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*(Sequence|Dialogue|Sound|AudioCandidate|Subtitle).*Dialog.qml/)
        failOnWarning(/file:.*Main.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/origins-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("剪辑来源", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "独立剪辑版本", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000)
        dialogueAudioController.cancel(); tryCompare(dialogueAudioController, "busy", false, 10000)
        soundAudioController.cancel(); tryCompare(soundAudioController, "busy", false, 10000)
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function add(type, key) {
        if (!sequenceProbeAvailable) skip("本机未配置实际媒体探测工作进程")
        var s = snapshot(), tracks = type === "video" ? s.sequence.videoTracks : s.sequence.audioTracks
        verify(sequenceSourceController.add(s, tracks[0].id, key, 0, 0), sequenceSourceController.message)
        tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        tracks = type === "video" ? snapshot().sequence.videoTracks : snapshot().sequence.audioTracks
        return tracks[0].clips[tracks[0].clips.length - 1].id
    }
    function origins(contentId) {
        var m = findChild(appWindow, "sequenceManagerDialog")
        m.showManager(version); tryCompare(m, "opened", true)
        control(m.contentItem, "inspectSequenceOrigins_" + contentId).clicked()
        var d = findChild(appWindow, "sequenceOriginsDialog"); tryCompare(d, "opened", true)
        verify(d.report.ready, d.localError); return d
    }
    function select(d, kind, id) {
        var choice = control(d.contentItem, "sequenceOriginChoice")
        var index = d.report.entries.findIndex(function(item) { return item.kind === kind && item.id === id })
        verify(index >= 0, "未找到来源 " + kind + " " + id)
        choice.currentIndex = index; choice.activated(index)
        compare(d.selected.id, id); return d.selected
    }
    function open(d) {
        var button = control(d.footer, "openSequenceOrigin"); verify(button.enabled); button.clicked()
        tryCompare(d, "visible", false)
        tryCompare(findChild(appWindow, "sequenceManagerDialog"), "visible", false)
    }
    function back(id) {
        control(appWindow.contentItem, "returnToSequenceOrigin").clicked()
        var m = findChild(appWindow, "sequenceManagerDialog"), d = findChild(appWindow, "sequenceOriginsDialog")
        tryCompare(m, "opened", true); tryCompare(d, "opened", true)
        compare(m.selectedVersion, version); compare(d.contentId, id); return d
    }
    function video() {
        verify(projectController.createScene()); var scene = projectController.scenes[0].id
        verify(projectController.createShot(scene)); var shot = projectController.shots[0].id
        verify(projectController.updateShot(shot, "同名镜头", "<b>保留为纯文本</b>"))
        var block = projectController.scriptBlocks[0].id
        verify(projectController.updateScriptBlock(block, "dialogue", "对应的剧本段落"))
        verify(projectController.setScriptBlockScene(block, scene)); verify(projectController.setShotScriptBlock(shot, block, true))
        verify(projectController.createBibleItem("character", "林岚", "<角色说明>"))
        var character = projectController.bibleItems[0].id
        verify(projectController.setShotBibleReference(shot, character, true))
        verify(projectController.importShotMediaAsset(shot, "video", localRec709VideoFixture, "video_candidate"))
        var key = sequenceSourceController.choices(snapshot(), "video")[0].key
        return {clip:add("video", key), shot:shot, scene:scene, block:block, character:character}
    }
    function line(block, scriptVersion) {
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot(block || "", scriptVersion || "", ""),
            {text:"天亮后见。", language:"中文", speakerKind:"narration", characterId:"", delivery:{}}, false), projectController.errorMessage)
        return projectController.dialogueLines[projectController.dialogueLines.length - 1].id
    }
    function recording(lineId, title) {
        verify(dialogueAudioController.importRecording(lineId, localWaveFixture, title, "原创测试录音", "authorized", "本人制作"))
        tryCompare(dialogueAudioController, "busy", false, 10000)
        compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        var candidates = projectController.dialogueAudioSnapshot(lineId).candidates
        return candidates[candidates.length - 1].id
    }
    function test_videoChainReadOnlyAndReturn() {
        var v = video(), before = JSON.stringify(snapshot().sequence), history = JSON.stringify(projectController.editSequenceHistory(snapshot()))
        var d = origins(v.clip)
        compare(d.selected.kind, "asset"); verify(!control(d.footer, "openSequenceOrigin").enabled)
        verify(control(d.contentItem, "sequenceOriginDetails").text.indexOf("未检查文件") >= 0)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-origin-asset.png").saved)
        select(d, "shot", v.shot); compare(control(d.contentItem, "sequenceOriginDetails").textFormat, TextEdit.PlainText)
        open(d); var shotDialog = findChild(appWindow, "shotDesignDialog"); tryCompare(shotDialog, "opened", true)
        compare(shotDialog.baseline.id, v.shot); shotDialog.close(); d = back(v.clip)
        select(d, "scene", v.scene); open(d)
        var sceneDialog = findChild(appWindow, "sceneDetailsDialog"); tryCompare(sceneDialog, "opened", true)
        compare(sceneDialog.baseline.scene.id, v.scene); sceneDialog.close(); d = back(v.clip)
        select(d, "script", v.block); open(d)
        tryVerify(function() { return appWindow.activeFocusItem && appWindow.activeFocusItem.objectName === "scriptBlockEditor_" + v.block })
        d = back(v.clip); select(d, "bible", v.character); open(d)
        tryVerify(function() { return appWindow.activeFocusItem && appWindow.activeFocusItem.objectName === "bibleOriginLabel" })
        d = back(v.clip); compare(appWindow.sequenceOriginError, "")
        compare(JSON.stringify(snapshot().sequence), before)
        compare(JSON.stringify(projectController.editSequenceHistory(snapshot())), history)
    }
    function test_staleDeletedIdentityAndSmallWindow() {
        var v = video(), d = origins(v.clip)
        select(d, "shot", v.shot)
        verify(projectController.createShot(v.scene)); var replacement = projectController.shots[1].id
        verify(projectController.updateShot(replacement, "同名镜头", "同名但不同身份"))
        verify(projectController.removeShot(v.shot)); verify(d.stale)
        verify(!control(d.footer, "openSequenceOrigin").enabled)
        control(d.footer, "refreshSequenceOrigins").clicked(); verify(!d.stale)
        var missing = select(d, "shot", v.shot); verify(!missing.available)
        verify(!d.report.entries.some(function(e) { return e.id === replacement }))
        verify(!control(d.footer, "openSequenceOrigin").enabled)
        appWindow.width = 800; appWindow.height = 620
        var choice = control(d.contentItem, "sequenceOriginChoice")
        choice.forceActiveFocus(); tryCompare(choice, "activeFocus", true)
        choice.currentIndex = 0; keyClick(Qt.Key_Down); compare(choice.currentIndex, 1)
        for (var item of [choice, control(d.contentItem, "sequenceOriginDetails"), control(d.footer, "refreshSequenceOrigins")]) {
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, item.objectName + "没有可访问名称")
            var point = item.mapToItem(appWindow.contentItem, 0, 0)
            verify(point.y >= 0 && point.y + item.height <= appWindow.height, "来源控件超出窗口")
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-origins.png").saved)
        keyClick(Qt.Key_Escape); tryCompare(d, "visible", false)
    }
    function test_exactCandidateScriptVersionAndSubtitle() {
        var block = projectController.scriptBlocks[0].id
        verify(projectController.updateScriptBlock(block, "dialogue", "原稿"))
        verify(projectController.createScriptVersion("中文", "original", ""), projectController.errorMessage)
        var first = projectController.scriptVersions[0]
        verify(projectController.createScriptVersion("中文", "user_edit", first.id), projectController.errorMessage)
        var second = projectController.scriptVersions[1]
        verify(projectController.updateScriptVersionBlock(first.id, first.blocks[0].id, "第一版内容"))
        verify(projectController.updateScriptVersionBlock(second.id, second.blocks[0].id, "第二版内容"))
        var lineId = line(second.blocks[0].id, second.id)
        recording(lineId, "同名录音"); var candidate = recording(lineId, "同名录音")
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(lineId), candidate, {status:"accepted"}))
        var clip = add("audio", "dialogue:" + lineId + ":" + candidate), d = origins(clip)
        select(d, "dialogueCandidate", candidate); open(d)
        var audio = findChild(appWindow, "dialogueAudioDialog"); tryCompare(audio, "opened", true)
        compare(audio.lineId, lineId); compare(audio.selected.id, candidate); audio.close(); d = back(clip)
        var source = select(d, "script", second.blocks[0].id); compare(source.versionId, second.id)
        verify(source.text.indexOf("第二版内容") >= 0); open(d)
        var card = appWindow.scriptVersionsView.itemAt(1), field = control(card, "scriptVersionBlock_" + second.blocks[0].id)
        tryCompare(field, "activeFocus", true); compare(field.text, "第二版内容")
        d = back(clip); d.close(); findChild(appWindow, "sequenceManagerDialog").close()
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(lineId)))
        var track = projectController.subtitleTracks[0]
        verify(projectController.bindEditSequenceSubtitles(snapshot(), "", track.id, 0, track.segments[0].endMilliseconds, 0), projectController.errorMessage)
        var m = findChild(appWindow, "sequenceManagerDialog"); m.showManager(version); tryCompare(m, "opened", true)
        control(m.contentItem, "openSequenceSubtitles").clicked()
        var subtitles = findChild(appWindow, "sequenceSubtitleDialog"); tryCompare(subtitles, "opened", true)
        var binding = control(subtitles.contentItem, "sequenceSubtitleBinding"); binding.currentIndex = 1; binding.activated(1)
        control(subtitles.contentItem, "inspectSequenceSubtitleOrigin").clicked(); tryCompare(d, "opened", true)
        select(d, "subtitle", track.id); open(d)
        var original = findChild(appWindow, "subtitleManagerDialog"); tryCompare(original, "opened", true)
        compare(original.selectedTrackId, track.id); original.close()
        d = back(snapshot().sequence.subtitleBindings[0].id)
    }
    function test_backgroundSoundOriginAndCandidate() {
        verify(projectController.saveSoundCue(projectController.soundCueSnapshot(), {title:"雨声", category:"ambience", directions:{usage:"夜晚窗边"}}))
        var cue = projectController.soundCues[0].id
        for (var i = 0; i < 2; ++i) {
            verify(soundAudioController.importRecording(cue, localWaveFixture, "同名环境声", "测试自制", "authorized", "本人制作"))
            tryCompare(soundAudioController, "busy", false, 10000); compare(soundAudioController.status, "completed", soundAudioController.message)
        }
        var candidate = projectController.soundCueSnapshot(cue).candidates[1].id
        verify(projectController.editSoundCandidate(projectController.soundCueSnapshot(cue), candidate, {status:"accepted"}))
        var clip = add("audio", "sound:" + cue + ":" + candidate), d = origins(clip)
        select(d, "soundCandidate", candidate); open(d)
        var audio = findChild(appWindow, "soundCandidateDialog"); tryCompare(audio, "opened", true)
        compare(audio.lineId, cue); compare(audio.selected.id, candidate); audio.close(); d = back(clip)
        select(d, "sound", cue); open(d)
        var manager = findChild(appWindow, "soundManagerDialog"); tryCompare(manager, "opened", true)
        compare(manager.cueId, cue); compare(control(manager.contentItem, "soundTitle").text, "雨声")
        verify(!manager.dirty); manager.close(); back(clip)
    }
    function test_crossEpisodeSourceAndOriginalVersionReturn() {
        var v = video(), episode = projectController.currentEpisodeId
        verify(projectController.createScene()); verify(projectController.moveScene(v.scene, 1))
        verify(projectController.applyStoryStructure(projectController.storyStructureSnapshot(), "split_episode", episode, v.scene), projectController.errorMessage)
        var destination = projectController.episodes[1].id
        verify(projectController.selectEpisode(episode))
        var before = JSON.stringify(snapshot().sequence), d = origins(v.clip), source = select(d, "shot", v.shot)
        compare(source.episodeId, destination); verify(source.warning.indexOf("其他分集") >= 0)
        open(d)
        var shot = findChild(appWindow, "shotDesignDialog"); tryCompare(shot, "opened", true)
        compare(projectController.currentEpisodeId, destination); compare(shot.baseline.id, v.shot)
        shot.close(); d = back(v.clip)
        compare(projectController.currentEpisodeId, episode); compare(JSON.stringify(snapshot().sequence), before)
    }
    function test_queuedNavigationDoesNotSurviveReopen() {
        var v = video(), path = projectController.currentProjectPath, d = origins(v.clip)
        select(d, "shot", v.shot)
        control(d.footer, "openSequenceOrigin").clicked()
        // 在延迟定位前关闭并重开同一作品；相同路径和身份不能复活旧窗口请求。
        verify(projectController.closeProject()); verify(projectController.openProject(path))
        wait(100)
        verify(!findChild(appWindow, "shotDesignDialog").visible)
        verify(!appWindow.sequenceOriginReturn.versionId)
    }
}
