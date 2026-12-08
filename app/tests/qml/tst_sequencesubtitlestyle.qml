import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceSubtitleStyleWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string bindingId: ""
    Component { id: main; SceneForgeApp.Main { visible:true; width:1100; height:900 } }
    function control(item, name) {
        var found = findChild(item, name); if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(sequencePlaybackAvailable, "需要实际画面工作进程")
        verify(projectController.setLibraryRoot(documentExportDirectory + "/subtitle-style-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("字幕动画", "", "series"))
        verify(projectController.saveDialogueLine(projectController.newDialogueSnapshot("", "", ""),
            {text:"字幕 <纯文本>", language:"中文", speakerKind:"narration", characterId:"", delivery:{}}, false))
        var line = projectController.dialogueLines[0].id
        verify(dialogueAudioController.importRecording(line, localWaveFixture, "配音", "自有样例", "authorized", "自有样例"))
        tryCompare(dialogueAudioController, "busy", false, 10000); compare(dialogueAudioController.status, "completed", dialogueAudioController.message)
        var candidate = projectController.dialogueAudioSnapshot(line).candidates[0].id
        verify(projectController.editDialogueAudio(projectController.dialogueAudioSnapshot(line), candidate, {status:"accepted"}))
        verify(projectController.createSubtitleFromDialogue(projectController.dialogueAudioSnapshot(line)))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "字幕版本", "中文", 25,1,320,180)
        verify(version.length > 0)
        var track = projectController.subtitleTracks[0]
        verify(projectController.bindEditSequenceSubtitles(snapshot(), "", track.id, 0, track.segments[0].endMilliseconds, 0))
        bindingId = snapshot().sequence.subtitleBindings[0].id
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        if (appWindow) appWindow.destroy(); appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000); verify(projectController.closeProject())
    }
    function field(d,name) { var c = control(d.contentItem,name); verify(c !== null,name); return c }
    function editor() {
        var manager = findChild(appWindow,"sequenceManagerDialog"); manager.showManager(version); tryCompare(manager,"opened",true)
        control(manager.contentItem,"openSequenceSubtitles").clicked()
        var bindings = findChild(appWindow,"sequenceSubtitleDialog"); tryCompare(bindings,"opened",true)
        var choice = control(bindings.contentItem,"sequenceSubtitleBinding"); choice.currentIndex = 1; choice.activated(1)
        control(bindings.footer,"openSubtitleStyle").clicked()
        var d = findChild(appWindow,"sequenceSubtitleStyleDialog"); tryCompare(d,"opened",true); verify(d.report.ready,d.localError); return d
    }
    function parameter(d,key) { var choice = field(d,"subtitleAnimationParameter"); choice.currentIndex = d.report.specs.findIndex(function(s){return s.key === key}); choice.activated(choice.currentIndex) }
    function addKey(d,frame,value) {
        field(d,"subtitleAnimationFrame").text = String(frame); field(d,"subtitleAnimationValue").text = String(value)
        field(d,"subtitleAnimationSetKey").clicked(); compare(d.localError,"")
    }
    function save(d) {
        field(d,"previewSubtitleStyle").clicked(); verify(d.impact.ready,d.localError); verify(d.impact.canApply)
        var confirm = field(d,"confirmSubtitleStyle"); confirm.forceActiveFocus(); tryCompare(confirm,"activeFocus",true); keyClick(Qt.Key_Space)
        verify(confirm.checked); field(d,"applySubtitleStyle").clicked(); compare(d.localError,""); verify(!d.stale)
    }
    function test_styleAnimationHistoryAndConfirmation() {
        var d = editor(); field(d,"subtitleStyle_x").text = ".2"; field(d,"subtitleStyle_color").text = "#FFFFCC00"
        compare(field(d,"subtitleStyleFont").editText, "")
        field(d,"subtitleCreateAnimation").clicked(); parameter(d,"opacity"); addKey(d,0,1); addKey(d,10,0)
        verify(!snapshot().sequence.subtitleBindings[0].style)
        field(d,"previewSubtitleStyle").clicked(); verify(d.impact.ready)
        var x = field(d,"subtitleStyle_x"); x.forceActiveFocus(); keyClick(Qt.Key_A,Qt.ControlModifier); keyClick(Qt.Key_0)
        verify(!d.impact.ready); x.text = ".2"; save(d)
        compare(snapshot().sequence.formatVersion,26); compare(snapshot().sequence.subtitleBindings[0].style.x,.2)
        compare(snapshot().sequence.subtitleBindings[0].style.fontFamily, "")
        compare(snapshot().sequence.subtitleBindings[0].style.animation.parameters.opacity.keys.length,2)
        d.close(); verify(projectController.undoEditSequence(snapshot())); verify(!snapshot().sequence.subtitleBindings[0].style)
        verify(projectController.redoEditSequence(snapshot())); var path = projectController.currentProjectPath
        verify(projectController.closeProject()); verify(projectController.openProject(path)); d = editor(); compare(field(d,"subtitleStyle_x").text,"0.2")
        d.style = null; save(d); verify(!snapshot().sequence.subtitleBindings[0].style)
    }
    function test_invalidAndAccessibleControls() {
        var d = editor(); field(d,"subtitleStyle_height").text = "0"; field(d,"previewSubtitleStyle").clicked(); verify(!d.impact.ready)
        field(d,"subtitleStyle_height").text = ".2"; field(d,"subtitleCreateAnimation").clicked(); parameter(d,"opacity")
        field(d,"subtitleAnimationFrame").text = "-1"; field(d,"subtitleAnimationSetKey").clicked(); verify(d.localError.length > 0)
        appWindow.width = 800; appWindow.height = 620
        for (var name of ["subtitleStyle_x","subtitleStyle_background","subtitleStyleFont","subtitleAnimationParameter","subtitleAnimationValue","previewSubtitleStyle"]) {
            var item = field(d,name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0,name)
            item.forceActiveFocus(); tryCompare(item,"activeFocus",true)
            tryVerify(function(){var p = item.mapToItem(d.contentItem,0,0); return p.y >= -1 && p.y+item.height <= d.contentItem.height+1},3000)
        }
        waitForRendering(appWindow.contentItem); verify(accessibilityTestProbe.captureWindow(appWindow,documentImportScreenshotPath+".subtitle-style.png").saved)
        verify(projectController.renameEditSequence(snapshot(),"新修订")); verify(d.stale); verify(!field(d,"applySubtitleStyle").enabled)
        verify(projectController.createEpisode("其他集")); tryCompare(d,"visible",false)
    }
    function test_actualSubtitleAnimationPixels() {
        var d = editor()
        for (var name of ["x","y"]) field(d,"subtitleStyle_"+name).text = "0"
        for (name of ["width","height"]) field(d,"subtitleStyle_"+name).text = "1"
        field(d,"subtitleStyle_background").text = "#FFFF0000"; field(d,"subtitleStyle_color").text = "#00000000"
        field(d,"subtitleCreateAnimation").clicked(); parameter(d,"opacity"); addKey(d,0,1); addKey(d,10,0); save(d)
        field(d,"playSubtitleStyle").clicked()
        var p = findChild(appWindow,"sequencePreviewDialog"); tryCompare(p,"opened",true); verify(p.previewPlan.ready,p.previewPlan.error)
        control(p.footer,"startSequencePreview").clicked(); tryCompare(sequencePreviewController,"status","playing",30000)
        sequencePreviewController.pause(true); tryCompare(sequencePreviewController,"status","paused",5000)
        verify(sequencePreviewController.seekFrame(5)); tryCompare(sequencePreviewController,"positionFrame",5,5000)
        var image = control(p.contentItem,"sequencePreviewImage")
        tryVerify(function(){var point=image.mapToItem(appWindow.contentItem,image.width/2,image.height/2); var c=accessibilityTestProbe.windowPixel(appWindow,point.x,point.y);
            return c.valid && c.red>=125 && c.red<=130 && c.green<=3 && c.blue<=3},5000)
        compare(sequencePreviewController.activeSubtitles[0].text,"字幕 <纯文本>")
        control(p.footer,"stopSequencePreview").clicked(); tryCompare(sequencePreviewController,"busy",false,15000)
    }
}
