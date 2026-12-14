import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceAudioAutomationWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible:true; width:1100; height:900 } }
    function control(item,name) {
        var found = findChild(item,name); if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child,name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*(?:SequenceAudioAutomation|SequenceManagerDialog).*qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/audio-automation-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("声音自动化","","series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(),"混音版本","中文",25,1,320,180)
        verify(version.length > 0); verify(projectController.addEditSequenceTrack(snapshot(),"audio","对白"))
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow,"active",true)
    }
    function cleanup() {
        sequenceExportController.cancel(); tryCompare(sequenceExportController,"busy",false,30000); sequenceExportController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController,"busy",false,15000); sequenceSourceController.clearReview()
        if (appWindow) appWindow.destroy(); appWindow = null
        projectController.retrySave(); tryCompare(projectController,"saveStatus","saved",5000); verify(projectController.closeProject())
    }
    function field(d,name) { var c = control(d.contentItem,name); verify(c !== null,name); return c }
    function editor(targetVersion) {
        var m = findChild(appWindow,"sequenceManagerDialog"); m.showManager(targetVersion || version); tryCompare(m,"opened",true)
        control(m.contentItem,"openAudioAutomation").clicked()
        var d = findChild(appWindow,"sequenceAudioAutomationDialog"); tryCompare(d,"opened",true); verify(d.report.ready,d.localError); return d
    }
    function addKey(d,sample,value) {
        field(d,"audioAutomationSample").text = String(sample); field(d,"audioAutomationValue").text = String(value)
        field(d,"audioAutomationSetKey").clicked(); compare(d.localError,"")
    }
    function save(d) {
        field(d,"previewAudioAutomation").clicked(); verify(d.impact.ready,d.localError); verify(d.impact.canApply)
        var confirm = field(d,"confirmAudioAutomation"); confirm.forceActiveFocus(); tryCompare(confirm,"activeFocus",true); keyClick(Qt.Key_Space)
        verify(confirm.checked); field(d,"applyAudioAutomation").clicked(); compare(d.localError,""); verify(!d.stale)
    }
    function addKnownAudioToVersion() {
        verify(sequenceProbeAvailable && sequencePlaybackAvailable)
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.importShotMediaAsset(projectController.shots[0].id,"audio",localAudioExportFixture,"audio_other"))
        var before = snapshot(), track = before.sequence.audioTracks[0].id
        var choices = sequenceSourceController.choices(before,"audio"); verify(choices.length > 0)
        verify(sequenceSourceController.add(before,track,choices[0].key,0,0))
        tryCompare(sequenceSourceController,"busy",false,30000)
        compare(sequenceSourceController.status,"completed",sequenceSourceController.message)
    }
    function exportMix(targetVersion, label) {
        var manager = findChild(appWindow,"sequenceManagerDialog"); manager.showManager(targetVersion); tryCompare(manager,"opened",true)
        control(manager.contentItem,"openSequenceExport").clicked()
        var dialog = findChild(appWindow,"sequenceExportDialog"); tryCompare(dialog,"opened",true); verify(dialog.planReady,JSON.stringify(dialog.planView))
        control(dialog.contentItem,"prepareSequenceExport").clicked(); tryCompare(sequenceExportController,"busy",false,90000)
        compare(sequenceExportController.status,"preview",sequenceExportController.message)
        var acknowledgement = control(dialog.contentItem,"sequenceExportAcknowledgement")
        verify(acknowledgement.visible); acknowledgement.forceActiveFocus(); tryCompare(acknowledgement,"activeFocus",true)
        keyClick(Qt.Key_Space); verify(acknowledgement.checked); verify(sequenceExportController.canExport)
        var stem = documentExportDirectory + "/audio-mix-ab-" + label + "-" + Date.now()
        verify(sequenceExportController.exportAudioTo("file:///" + stem.replace(/\\/g,"/")))
        tryCompare(sequenceExportController,"busy",false,120000)
        compare(sequenceExportController.status,"completed",sequenceExportController.message)
        var report = sequenceExportController.report
        compare(report.versionId,targetVersion)
        compare(report.container,"wav"); compare(report.audioSampleRate,48000); compare(report.audioChannels,2); compare(report.audioSampleCount,48000)
        var wav = accessibilityTestProbe.inspectPcmWav(stem + ".wav")
        verify(wav.ok,"PCM WAV 独立检查失败"); compare(wav.sampleCount,48000); verify(wav.nonZeroSamples > 0)
        var manifest = accessibilityTestProbe.readLocalJsonObject(stem + ".sceneforge.json")
        verify(manifest.ok); verify(manifest.object.outputSha256 && manifest.object.outputSha256.length === 64)
        compare(manifest.object.versionId,targetVersion)
        verify(manifest.object.sources.some(function(source) { return source.sourceSha256 && source.sourceSha256.length === 64 }))
        dialog.close(); tryCompare(dialog,"opened",false)
        return {digest:manifest.object.outputSha256,peak:wav.peak,rms:wav.rms,manifest:manifest.object}
    }
    function test_keysFadesSaveReopenUndo() {
        var d = editor(); addKey(d,0,-12); addKey(d,48000,0)
        field(d,"fadeInFirstSample").text = "0"; field(d,"fadeInEndSample").text = "12000"; field(d,"fadeInSet").clicked(); compare(d.localError,"")
        field(d,"fadeOutFirstSample").text = "72000"; field(d,"fadeOutEndSample").text = "96000"; field(d,"fadeOutSet").clicked(); save(d)
        var data = snapshot().sequence.audioTracks[0].automation
        compare(data.gainDb.keys.length,2); compare(data.fadeIn.endSample,"12000"); compare(data.fadeOut.endSample,"96000")
        verify(projectController.undoEditSequence(snapshot())); verify(!snapshot().sequence.audioTracks[0].automation)
        verify(projectController.redoEditSequence(snapshot())); compare(snapshot().sequence.audioTracks[0].automation,data)
        var path = projectController.currentProjectPath; verify(projectController.closeProject()); verify(projectController.openProject(path)); compare(snapshot().sequence.audioTracks[0].automation,data)
        d = editor(); field(d,"clearAudioAutomation").clicked(); save(d); verify(!snapshot().sequence.audioTracks[0].automation)
    }
    function test_disableAndConfirmationChanges() {
        var d = editor(); var choice = field(d,"audioAutomationParameter"); choice.currentIndex = 1; choice.activated(1)
        field(d,"audioAutomationValue").text = "-0.5"; field(d,"audioAutomationSetBase").clicked(); save(d)
        compare(snapshot().sequence.audioTracks[0].automation.balance.value,-.5)
        var enabled = field(d,"audioAutomationEnabled"); enabled.forceActiveFocus(); keyClick(Qt.Key_Space)
        field(d,"previewAudioAutomation").clicked(); verify(d.impact.canApply)
        field(d,"audioAutomationValue").text = ".25"; field(d,"audioAutomationSetBase").clicked(); verify(!d.impact.ready); verify(!field(d,"applyAudioAutomation").enabled)
        save(d); compare(snapshot().sequence.audioTracks[0].automation.enabled,false); compare(snapshot().sequence.audioTracks[0].automation.balance.value,.25)
    }
    function test_trackProcessorStackSaveDisableUndoAndReopen() {
        var d = editor()
        d.addEffect("eqLow"); d.addEffect("compressor"); d.addEffect("denoise"); d.addEffect("reverb"); d.addEffect("limiter")
        compare(d.effects.length,5)
        compare(d.effects[4].parameters.attackMs,5); compare(d.effects[4].parameters.releaseMs,50)
        compare(field(d,"audioEffectParameter_4_attackMs").text,"5")
        var gain = field(d,"audioEffectParameter_0_gainDb"); compare(gain.text,"0")
        gain.forceActiveFocus(); gain.selectAll(); gain.text = "6"; keyClick(Qt.Key_Return)
        compare(d.localError,"")
        save(d)
        var effects = snapshot().sequence.audioTracks[0].effects
        compare(effects.length,5); compare(effects[0].kind,"eqLow"); compare(effects[0].parameters.gainDb,6)
        verify(effects.every(function(effect) { return effect.enabled }))
        verify(projectController.undoEditSequence(snapshot())); compare((snapshot().sequence.audioTracks[0].effects || []).length,0)
        verify(projectController.redoEditSequence(snapshot())); compare(snapshot().sequence.audioTracks[0].effects,effects)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path)); compare(snapshot().sequence.audioTracks[0].effects,effects)
        d = editor(); d.toggleEffect(0,false); save(d)
        effects = snapshot().sequence.audioTracks[0].effects
        verify(!effects[0].enabled); verify(effects.slice(1).every(function(effect) { return effect.enabled }))
        compare(d.effectLabel("denoise"),qsTr("频谱降噪"))
    }
    function test_independentMixVersionsProduceDifferentPcmExports() {
        addKnownAudioToVersion()
        var originalVersion = version
        var manager = findChild(appWindow,"sequenceManagerDialog"); manager.showManager(originalVersion); tryCompare(manager,"opened",true)
        field(manager,"sequenceVersionName").text = "混音版本 B"
        field(manager,"copySequence").clicked()
        var alternateVersion = manager.selectedVersion
        verify(alternateVersion.length > 0 && alternateVersion !== originalVersion)
        verify(manager.sequence.name.indexOf("混音版本 B") === 0)

        var d = editor(alternateVersion)
        var trackIndex = d.report.targets.findIndex(function(target) { return target.kind === "track" })
        verify(trackIndex >= 0)
        var targets = field(d,"audioAutomationTarget"); targets.currentIndex = trackIndex; targets.activated(trackIndex)
        field(d,"audioAutomationParameter").currentIndex = 0; field(d,"audioAutomationParameter").activated(0)
        field(d,"audioAutomationValue").text = "-12"; field(d,"audioAutomationSetBase").clicked(); compare(d.localError,"")
        save(d); compare(d.baseline.sequence.versionId,alternateVersion)
        compare(snapshot().sequence.audioTracks[0].automation,undefined)
        var originalAfterEdit = projectController.editSequenceSnapshot(originalVersion)
        verify(originalAfterEdit.sequence); compare(originalAfterEdit.sequence.audioTracks[0].automation,undefined)
        compare(JSON.stringify(originalAfterEdit.sequence.audioTracks[0].effects || []),"[]")
        compare(JSON.stringify(projectController.editSequenceSnapshot(alternateVersion).sequence.audioTracks[0].automation.gainDb.value),"-12")
        d.close(); tryCompare(d,"opened",false)

        var beforeExports = JSON.stringify(projectController.editSequenceSnapshot(originalVersion).sequence)
        var mixA1 = exportMix(originalVersion,"A-before")
        var mixB = exportMix(alternateVersion,"B-attenuated")
        var mixA2 = exportMix(originalVersion,"A-after")
        verify(mixA1.digest !== mixB.digest,"不同版本摘要／峰值：A=" + mixA1.digest + "/" + mixA1.peak + ", B=" + mixB.digest + "/" + mixB.peak)
        compare(mixA1.digest,mixA2.digest,"原版本 A 在编辑／导出版本 B 前后必须保持相同的 PCM 输出")
        compare(mixA1.manifest.sources[0].sourceSha256,mixB.manifest.sources[0].sourceSha256)
        compare(JSON.stringify(projectController.editSequenceSnapshot(originalVersion).sequence),beforeExports)
    }
    function test_invalidStaleLocksKeyboard() {
        var d = editor(); addKey(d,0,-12)
        field(d,"audioAutomationSample").text = "0.5"; field(d,"audioAutomationSetKey").clicked(); verify(d.localError.length > 0); compare(d.curve.keys.length,1)
        field(d,"audioAutomationValue").text = "25"; field(d,"audioAutomationSetBase").clicked(); verify(d.localError.length > 0)
        field(d,"fadeInFirstSample").text = "48000"; field(d,"fadeInEndSample").text = "0"; field(d,"fadeInSet").clicked(); verify(d.localError.length > 0); compare(d.envelope.fadeIn,null)
        appWindow.width = 900; appWindow.height = 620
        waitForRendering(appWindow.contentItem)
        for (var name of ["audioAutomationTarget","audioAutomationValue","audioAutomationSample","audioAutomationKeys","fadeOutEndSample","previewAudioAutomation"]) {
            var item = field(d,name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0,name)
            item.forceActiveFocus(); tryCompare(item,"activeFocus",true)
            waitForRendering(appWindow.contentItem)
            tryVerify(function() { var point = item.mapToItem(d.contentItem,0,0); return point.y >= -1 && point.y + item.height <= d.contentItem.height + 1 },3000)
        }
        field(d,"audioAutomationTarget").forceActiveFocus(); waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow,documentImportScreenshotPath + ".audio-automation.png").saved)
        verify(projectController.renameEditSequence(snapshot(),"新修订")); verify(d.stale); verify(!field(d,"applyAudioAutomation").enabled)
        control(d.footer,"refreshAudioAutomation").clicked(); verify(!d.stale)
        verify(projectController.setEditSequenceLocked(snapshot(),snapshot().sequence.audioTracks[0].id,true))
        control(d.footer,"refreshAudioAutomation").clicked(); verify(d.target.locked); verify(!field(d,"audioAutomationSetBase").enabled)
        verify(projectController.createEpisode("其他分集")); tryCompare(d,"visible",false)
    }
    function test_emptyTargetsAndCancel() {
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(),"空声音","中文",25,1,320,180)
        verify(projectController.removeEditSequenceTrack(snapshot(),snapshot().sequence.audioTracks[0].id,true))
        var d = editor(); verify(!d.editable); verify(!field(d,"previewAudioAutomation").enabled)
        keyClick(Qt.Key_Escape); tryCompare(d,"visible",false); compare(snapshot().sequence.audioTracks.length,0)
    }
}
