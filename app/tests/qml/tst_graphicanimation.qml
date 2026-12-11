import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "GraphicAnimationWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string clipId: ""
    Component { id: main; SceneForgeApp.Main { visible:true; width:1100; height:900 } }
    function control(item, name) {
        var found = findChild(item, name); if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*(?:GraphicAnimation|Sequence.*Dialog).*qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/animation-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("动态图形", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "片头", "中文", 25,1,320,180)
        verify(version.length > 0)
        verify(projectController.addEditSequenceTrack(snapshot(), "graphic", "标题轨"))
        var track = snapshot().sequence.graphicTracks[0].id
        verify(projectController.saveEditSequenceGraphic(snapshot(), track, "", {alignment:"center",bold:false,color:"#FFFF0000",end:"100",
            fontFamily:"",fontSize:.08,height:1,kind:"rectangle",mode:"frames",name:"红色片头",start:"0",text:"",width:1,x:0,y:0}))
        clipId = snapshot().sequence.graphicTracks[0].clips[0].id
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow,"active",true)
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController,"busy",false,15000); sequencePreviewController.reset()
        if (appWindow) appWindow.destroy(); appWindow = null
        projectController.retrySave(); tryCompare(projectController,"saveStatus","saved",5000); verify(projectController.closeProject())
    }
    function field(d,name) { var c = control(d.contentItem,name); verify(c !== null,name); return c }
    function editor() {
        var m = findChild(appWindow,"sequenceManagerDialog"); m.showManager(version); tryCompare(m,"opened",true)
        control(m.contentItem,"openSequenceGraphics").clicked()
        var graphics = findChild(appWindow,"sequenceGraphicsDialog"); tryCompare(graphics,"opened",true); graphics.loadGraphic(clipId)
        control(graphics.contentItem,"openGraphicAnimation").clicked()
        var d = findChild(appWindow,"graphicAnimationDialog"); tryCompare(d,"opened",true); verify(d.report.ready,d.localError); return d
    }
    function parameter(d,key) { var c = field(d,"graphicAnimationParameter"); c.currentIndex = d.report.specs.findIndex(function(s) { return s.key === key }); c.activated(c.currentIndex) }
    function addKey(d,frame,value) {
        field(d,"graphicAnimationFrame").text = String(frame); field(d,"graphicAnimationValue").text = String(value)
        field(d,"graphicAnimationSetKey").clicked(); compare(d.localError,"")
    }
    function save(d) {
        field(d,"previewGraphicAnimation").clicked(); verify(d.impact.ready,d.localError); verify(d.impact.canApply)
        var confirm = field(d,"confirmGraphicAnimation"); confirm.forceActiveFocus(); tryCompare(confirm,"activeFocus",true); keyClick(Qt.Key_Space)
        verify(confirm.checked); field(d,"applyGraphicAnimation").clicked(); compare(d.localError,""); verify(!d.stale)
    }
    function test_editSaveUndoAndReopen() {
        var d = editor(); parameter(d,"offsetX"); addKey(d,0,0); addKey(d,50,.5)
        compare(d.curve.keys.length,2); verify(!snapshot().sequence.graphicTracks[0].clips[0].animation)
        field(d,"previewGraphicAnimation").clicked(); verify(d.impact.ready)
        field(d,"graphicAnimationValue").forceActiveFocus(); keyClick(Qt.Key_A,Qt.ControlModifier)
        keyClick(Qt.Key_0); keyClick(Qt.Key_Period); keyClick(Qt.Key_2); keyClick(Qt.Key_5)
        verify(!d.impact.ready)
        field(d,"graphicAnimationKeys").select(1); field(d,"graphicAnimationValue").text = ".25"; field(d,"graphicAnimationUpdateKey").clicked()
        compare(d.curve.keys[1].time.numerator,"2"); compare(d.curve.keys[1].value,.25); save(d)
        compare(snapshot().sequence.formatVersion,25); compare(snapshot().sequence.graphicTracks[0].clips[0].animation.parameters.offsetX.keys.length,2)
        d.close(); verify(projectController.undoEditSequence(snapshot())); verify(!snapshot().sequence.graphicTracks[0].clips[0].animation)
        verify(projectController.redoEditSequence(snapshot())); var path = projectController.currentProjectPath
        verify(projectController.closeProject()); verify(projectController.openProject(path)); d = editor(); parameter(d,"offsetX"); compare(d.curve.keys[1].value,.25)
        var enabled = field(d,"graphicAnimationEnabled"); enabled.forceActiveFocus(); keyClick(Qt.Key_Space); verify(!d.animation.enabled); save(d)
        verify(!snapshot().sequence.graphicTracks[0].clips[0].animation.enabled)
        field(d,"removeGraphicAnimation").clicked(); save(d); verify(!snapshot().sequence.graphicTracks[0].clips[0].animation)
    }
    function test_invalidValuesStaleAndKeyboard() {
        var d = editor(); parameter(d,"opacity"); addKey(d,0,1)
        field(d,"graphicAnimationFrame").text = "100"; field(d,"graphicAnimationSetKey").clicked(); verify(d.localError.length > 0); compare(d.curve.keys.length,1)
        field(d,"graphicAnimationValue").text = "2"; field(d,"graphicAnimationSetBase").clicked(); verify(d.localError.length > 0)
        field(d,"graphicAnimationValue").text = ".5"; field(d,"graphicAnimationSetBase").clicked(); compare(d.localError,"")
        appWindow.width = 800; appWindow.height = 620
        waitForRendering(appWindow.contentItem)
        for (var name of ["graphicAnimationParameter","graphicAnimationValue","graphicAnimationFrame","graphicAnimationKeys","previewGraphicAnimation"]) {
            var item = field(d,name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0,name)
            item.forceActiveFocus(); tryCompare(item,"activeFocus",true)
            waitForRendering(appWindow.contentItem)
            tryVerify(function() { var point = item.mapToItem(d.contentItem,0,0); return point.y >= -1 && point.y + item.height <= d.contentItem.height + 1 },3000)
        }
        waitForRendering(appWindow.contentItem); verify(accessibilityTestProbe.captureWindow(appWindow,documentImportScreenshotPath + ".graphic-animation.png").saved)
        verify(projectController.renameEditSequence(snapshot(),"新修订")); verify(d.stale); verify(!field(d,"applyGraphicAnimation").enabled)
        control(d.footer,"refreshGraphicAnimation").clicked(); verify(!d.stale)
        verify(projectController.createEpisode("其他分集")); tryCompare(d,"visible",false)
    }
    function test_actualMiddleFrameAndDisable() {
        verify(sequencePlaybackAvailable,"需要实际画面工作进程")
        var d = editor(); parameter(d,"opacity"); addKey(d,0,1); addKey(d,50,0); save(d)
        function play() {
            control(d.footer,"playGraphicAnimation").clicked()
            var p = findChild(appWindow,"sequencePreviewDialog"); tryCompare(p,"opened",true); verify(p.previewPlan.ready,p.previewPlan.error)
            control(p.footer,"startSequencePreview").clicked(); tryCompare(sequencePreviewController,"status","playing",30000)
            sequencePreviewController.pause(true); tryCompare(sequencePreviewController,"status","paused",5000)
            verify(sequencePreviewController.seekFrame(25)); tryCompare(sequencePreviewController,"positionFrame",25,5000); return p
        }
        function pixel(p) {
            var image = control(p.contentItem,"sequencePreviewImage"), point = image.mapToItem(appWindow.contentItem,image.width/2,image.height/2)
            return accessibilityTestProbe.windowPixel(appWindow,point.x,point.y)
        }
        function stop(p) { control(p.footer,"stopSequencePreview").clicked(); tryCompare(sequencePreviewController,"busy",false,15000); p.close(); tryCompare(p,"visible",false) }
        var p = play(); tryVerify(function() { var c = pixel(p); return c.valid && c.red >= 125 && c.red <= 130 && c.green <= 3 && c.blue <= 3 },5000); stop(p)
        var enabled = field(d,"graphicAnimationEnabled"); enabled.forceActiveFocus(); keyClick(Qt.Key_Space); save(d)
        p = play(); tryVerify(function() { var c = pixel(p); return c.valid && c.red >= 250 && c.green <= 3 && c.blue <= 3 },5000); stop(p)
    }
}
