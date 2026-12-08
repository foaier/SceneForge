import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceMotionWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 900; height: 680 } }
    function control(item, name) {
        var found = findChild(item,name); if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found=control(child,name); if (found) return found }
        return null
    }
    function field(d,name) { var value=control(d.contentItem,name); verify(value !== null,name); return value }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*Sequence.*\.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory+"/motion-"+Date.now()+"-"+Math.random()))
        verify(projectController.createProject("运动效果","","series")); verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        version=projectController.createEditSequence(projectController.editSequenceSnapshot(),"运动剪辑","中文",25,1,160,120); verify(version.length>0)
        appWindow=main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow,"active",true)
    }
    function cleanup() {
        sequenceMotionController.clear(); tryCompare(sequenceMotionController,"busy",false,15000)
        sequenceEffectReferenceController.clear(); tryCompare(sequenceEffectReferenceController,"busy",false,15000)
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController,"busy",false,15000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController,"busy",false,15000); sequenceSourceController.clearReview()
        if (appWindow) appWindow.destroy(); appWindow=null
        projectController.retrySave(); tryCompare(projectController,"saveStatus","saved",5000); verify(projectController.closeProject())
    }
    function editor(region) {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id,"video",region ? localMotionRegionFixture : localMotionCameraFixture,"video_reference"))
        var choice=sequenceSourceController.choices(snapshot(),"video")[0]
        verify(sequenceSourceController.add(snapshot(),snapshot().sequence.videoTracks[0].id,choice.key,0,0))
        tryCompare(sequenceSourceController,"busy",false,15000); compare(sequenceSourceController.status,"completed",sequenceSourceController.message)
        var manager=findChild(appWindow,"sequenceManagerDialog"); manager.showManager(version); tryCompare(manager,"opened",true)
        control(manager.contentItem,"openSequenceVideoEffects").clicked()
        var d=findChild(appWindow,"sequenceVideoEffectsDialog"); tryCompare(d,"opened",true)
        field(d,"sequenceEffectsKind").currentIndex=region ? 11 : 10; field(d,"addSequenceVideoEffect").clicked()
        compare(d.selectedEffect.kind,region ? "trackedMask" : "stabilize"); verify(!d.selectedEffect.enabled)
        field(d,"sequenceMotionEndFrame").text="20"; field(d,"sequenceMotionDimension").currentIndex=0
        if (region) {
            field(d,"sequenceMotionRegionX").text=String(26/160); field(d,"sequenceMotionRegionY").text=String(35/120)
            field(d,"sequenceMotionRegionWidth").text=String(32/160); field(d,"sequenceMotionRegionHeight").text=String(24/120)
        }
        return d
    }
    function analyze(d,status) {
        var button=field(d,"startSequenceMotion"); verify(button.enabled,sequenceMotionController.message); button.clicked()
        verify(sequenceMotionController.busy); verify(field(d,"cancelSequenceMotion").enabled)
        verify(!field(d,"applySequenceVideoEffects").enabled)
        tryCompare(sequenceMotionController,"busy",false,30000); compare(sequenceMotionController.status,status,sequenceMotionController.message)
    }
    function save(d) {
        field(d,"previewSequenceVideoEffects").clicked(); verify(d.impact.ready && d.impact.canApply,d.localError)
        compare(d.impact.motionWarning,""); field(d,"confirmSequenceVideoEffects").checked=true
        field(d,"applySequenceVideoEffects").clicked(); verify(!d.stale,d.localError)
    }
    function test_cameraCandidateCorrectionsPersistenceAndPlayback() {
        var d=editor(false), before=JSON.stringify(snapshot().sequence), motion=field(d,"sequenceMotionPanel")
        analyze(d,"ready"); compare(sequenceMotionController.summary.locatedFrames,20)
        var key=sequenceMotionController.requestKey
        d.setCurve("offsetX",{value:.02,keys:[]}); compare(sequenceMotionController.requestKey,key); compare(sequenceMotionController.status,"ready")
        field(d,"sequenceMotionInspectFrame").text="15"; compare(motion.sample.frame,15); verify(motion.sample.located)
        field(d,"loadSequenceEffectReference").clicked(); tryCompare(sequenceEffectReferenceController,"busy",false,20000)
        compare(sequenceEffectReferenceController.status,"ready",sequenceEffectReferenceController.message)
        var picture=field(d,"sequenceMotionReferenceImage"); tryCompare(picture,"status",Image.Ready,5000)
        picture.forceActiveFocus(); tryCompare(picture,"activeFocus",true)
        tryVerify(function() { var p=picture.mapToItem(appWindow.contentItem,0,0); return p.y>=0 && p.y+picture.height<appWindow.height },3000)
        verify(accessibilityTestProbe.captureWindow(appWindow,documentImportScreenshotPath+".sequence-motion.png").saved)
        var adopt=field(d,"adoptSequenceMotion"); adopt.forceActiveFocus(); tryCompare(adopt,"activeFocus",true); keyClick(Qt.Key_Space)
        verify(d.selectedEffect.motion); verify(d.selectedEffect.enabled); verify(motion.stored.valid)
        compare(JSON.stringify(snapshot().sequence),before)
        var mode=field(d,"sequenceEffectMode"); mode.currentIndex=1; mode.activated(1); compare(d.selectedEffect.mode,"lock")
        save(d); compare(snapshot().sequence.formatVersion,24); verify(motion.stored.valid)
        compare(d.selectedEffect.parameters.offsetX.value,.02)
        control(d.footer,"previewSavedSequenceEffects").clicked()
        var preview=findChild(appWindow,"sequencePreviewDialog"); tryCompare(preview,"opened",true)
        control(preview.footer,"startSequencePreview").clicked(); tryCompare(sequencePreviewController,"status","playing",30000)
        control(preview.footer,"stopSequencePreview").clicked(); tryCompare(sequencePreviewController,"busy",false,15000); preview.close()
        var saved=JSON.stringify(snapshot().sequence), path=projectController.currentProjectPath
        d.close(); findChild(appWindow,"sequenceManagerDialog").close()
        verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence),saved)
        verify(projectController.undoEditSequence(snapshot())); verify(!(snapshot().sequence.videoTracks[0].clips[0].effects || []).length)
        verify(projectController.redoEditSequence(snapshot())); compare(JSON.stringify(snapshot().sequence.videoTracks),JSON.stringify(JSON.parse(saved).videoTracks))
    }
    function test_regionLossPartialAdoptionAndSeedCoordinates() {
        var d=editor(true), before=JSON.stringify(snapshot().sequence), motion=field(d,"sequenceMotionPanel")
        field(d,"loadSequenceEffectReference").clicked(); tryCompare(sequenceEffectReferenceController,"busy",false,20000)
        compare(sequenceEffectReferenceController.status,"ready",sequenceEffectReferenceController.message)
        var pointer=field(d,"sequenceMotionPointer"), picture=field(d,"sequenceMotionReferenceImage")
        tryCompare(picture,"status",Image.Ready,5000); picture.forceActiveFocus(); tryCompare(picture,"activeFocus",true)
        mousePress(pointer,pointer.width*26/160,pointer.height*35/120)
        mouseRelease(pointer,pointer.width*58/160,pointer.height*59/120)
        verify(Math.abs(motion.region.x-26/160)<.01)
        field(d,"sequenceMotionEndFrame").text="25"; analyze(d,"partial")
        compare(sequenceMotionController.summary.locatedEndFrame,23); verify(!field(d,"adoptSequenceMotion").enabled)
        field(d,"sequenceMotionInspectFrame").text="23"; verify(!motion.sample.located); verify(motion.sample.reason.length>0)
        field(d,"acceptSequenceMotionPartial").checked=true; field(d,"adoptSequenceMotion").clicked()
        compare(d.selectedEffect.endFrame,23); verify(d.selectedEffect.motion); verify(motion.stored.valid)
        compare(JSON.stringify(snapshot().sequence),before)
        field(d,"editSequenceMotionSeedMask").checked=true; compare(motion.referenceFrame,0)
        var mask=field(d,"sequenceMaskEditor"); verify(mask.visible); verify(mask.referenceNote.indexOf("起帧")>=0)
        field(d,"sequenceMaskFrame").text="10"; compare(motion.referenceFrame,0)
        save(d); verify(motion.stored.valid)
        // 重新打开仍允许在已缩短范围外分析或查看丢失帧，原作用范围保持到再次采用。
        d.refresh(); compare(field(d,"sequenceMotionEndFrame").text,"25")
        field(d,"sequenceMotionInspectFrame").text="23"; field(d,"loadSequenceEffectReference").clicked()
        tryCompare(sequenceEffectReferenceController,"busy",false,20000); compare(sequenceEffectReferenceController.status,"ready",sequenceEffectReferenceController.message)
        analyze(d,"partial"); compare(d.selectedEffect.endFrame,23)
        field(d,"sequenceMotionFirstFrame").text="1"; field(d,"sequenceMotionEndFrame").text="20"
        analyze(d,"ready"); var preserved=JSON.stringify(d.selectedEffect)
        field(d,"adoptSequenceMotion").clicked(); compare(JSON.stringify(d.selectedEffect),preserved); verify(motion.error.indexOf("起帧")>=0)
        field(d,"resetSequenceMotionSeed").checked=true; field(d,"adoptSequenceMotion").clicked()
        compare(d.selectedEffect.firstFrame,1); compare(d.selectedEffect.mask.keys.length,0)
        verify(!field(d,"resetSequenceMotionSeed").checked); verify(motion.stored.valid)
    }
    function test_cancelInvalidationAndClose() {
        var d=editor(false), before=JSON.stringify(snapshot().sequence)
        field(d,"startSequenceMotion").clicked(); verify(sequenceMotionController.busy)
        field(d,"cancelSequenceMotion").clicked(); tryCompare(sequenceMotionController,"busy",false,15000)
        compare(sequenceMotionController.status,"cancelled"); verify(!projectController.audioIoBusy)
        field(d,"sequenceMotionEndFrame").text="1"; verify(!field(d,"startSequenceMotion").enabled)
        field(d,"sequenceMotionEndFrame").text="20"; analyze(d,"ready"); field(d,"adoptSequenceMotion").clicked()
        field(d,"sequenceEffectsKind").currentIndex=1; field(d,"addSequenceVideoEffect").clicked()
        field(d,"moveSequenceEffectUp").clicked(); field(d,"sequenceEffectsList").currentIndex=1
        verify(!field(d,"sequenceMotionPanel").stored.valid)
        field(d,"previewSequenceVideoEffects").clicked(); verify(d.impact.motionWarning.length>0)
        analyze(d,"ready"); field(d,"adoptSequenceMotion").clicked(); verify(field(d,"sequenceMotionPanel").stored.valid)
        field(d,"startSequenceMotion").clicked(); verify(sequenceMotionController.busy); d.close()
        tryCompare(sequenceMotionController,"busy",false,15000); compare(sequenceMotionController.status,"idle")
        compare(JSON.stringify(snapshot().sequence),before)
        d.showEditor(snapshot()); tryCompare(d,"opened",true)
        field(d,"sequenceEffectsKind").currentIndex=10; field(d,"addSequenceVideoEffect").clicked()
        field(d,"sequenceMotionEndFrame").text="20"; analyze(d,"ready")
        verify(projectController.renameEditSequence(snapshot(),"新修订"),projectController.errorMessage)
        tryCompare(sequenceMotionController,"busy",false,15000); verify(d.stale); verify(!field(d,"adoptSequenceMotion").enabled)
    }
}
