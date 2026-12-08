import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceAnnotationsWorkflow"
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
    function items() { return projectController.editSequenceAnnotations(snapshot()).items }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/annotations-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("版本待办", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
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
    function manager() {
        control(appWindow.contentItem, "openSequenceManager").clicked()
        var m = findChild(appWindow, "sequenceManagerDialog"); tryCompare(m, "opened", true); return m
    }
    function annotations(m) {
        control(m.contentItem, "openSequenceAnnotations").clicked()
        var d = findChild(appWindow, "sequenceAnnotationsDialog"); tryCompare(d, "opened", true); return d
    }
    function editor(d) {
        control(d.contentItem, "addSequenceAnnotation").clicked()
        var e = findChild(appWindow, "sequenceAnnotationDialog"); tryCompare(e, "opened", true); return e
    }
    function save(e) { control(e.footer, "saveSequenceAnnotation").clicked(); tryCompare(e, "visible", false) }
    function fill(e, frame) {
        var kind = control(e.contentItem, "annotationKind"); kind.currentIndex = 2; kind.activated(2)
        control(e.contentItem, "annotationTitle").text = "核对停顿 <test>"
        control(e.contentItem, "annotationBody").text = "对白结束后，检查镜头是否过早切换。"
        control(e.contentItem, "annotationPosition").text = String(frame)
    }
    function test_createCompleteFilterDeleteUndoAndCopy() {
        var m = manager(), d = annotations(m), e = editor(d)
        var media = JSON.stringify(snapshot().sequence.videoTracks)
        fill(e, 17); save(e); compare(items().length, 1)
        var id = items()[0].id
        control(d.contentItem, "editAnnotation_" + id).clicked(); tryCompare(e, "opened", true)
        control(e.contentItem, "annotationCompleted").checked = true; save(e)
        verify(items()[0].completed); compare(items()[0].frame, 17)
        var filter = control(d.contentItem, "sequenceAnnotationFilter"), list = control(d.contentItem, "sequenceAnnotationsList")
        filter.currentIndex = 1; compare(list.count, 0); filter.currentIndex = 2; compare(list.count, 1)
        compare(JSON.stringify(snapshot().sequence.videoTracks), media)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-annotations.png").saved)
        d.close(); var copy = projectController.copyEditSequence(snapshot(), "副本"); verify(copy.length > 0)
        var savedCopy = JSON.stringify(projectController.editSequenceSnapshot(copy).sequence)
        m.refresh(version); d = annotations(m)
        control(d.contentItem, "removeAnnotation_" + id).clicked()
        var removal = findChild(appWindow, "removeSequenceAnnotationDialog"); tryCompare(removal, "opened", true)
        keyClick(Qt.Key_Escape); tryCompare(removal, "visible", false); compare(items().length, 1)
        control(d.contentItem, "removeAnnotation_" + id).clicked(); tryCompare(removal, "opened", true)
        control(removal.footer, "confirmRemoveSequenceAnnotation").clicked(); compare(items().length, 0)
        d.close(); control(m.contentItem, "undoSequence").clicked(); compare(items().length, 1); verify(items()[0].completed)
        compare(JSON.stringify(projectController.editSequenceSnapshot(copy).sequence), savedCopy)
        m.refresh(copy); d = annotations(m); compare(d.report.items[0].frame, 17)
        control(d.contentItem, "editAnnotation_" + id).clicked(); tryCompare(e, "opened", true)
        control(e.contentItem, "annotationPosition").text = "30"; save(e)
        compare(items()[0].frame, 17); compare(projectController.editSequenceAnnotations(projectController.editSequenceSnapshot(copy)).items[0].frame, 30)
    }
    function test_invalidInputTimecodeStaleAndKeyboard() {
        appWindow.width = 800; appWindow.height = 620
        var m = manager(), d = annotations(m), e = editor(d); fill(e, 17)
        var mode = control(e.contentItem, "annotationPositionMode"), position = control(e.contentItem, "annotationPosition")
        mode.currentIndex = 1; mode.activated(1); compare(position.text, "00:00:00:17")
        mode.currentIndex = 2; mode.activated(2); compare(mode.currentIndex, 1); compare(position.text, "00:00:00:17")
        verify(e.localError.length > 0); position.text = "bad"
        control(e.footer, "saveSequenceAnnotation").clicked(); verify(e.visible); compare(items().length, 0)
        position.text = "00:00:00:17"
        for (var name of ["annotationKind", "annotationTitle", "annotationPositionMode", "annotationPosition", "annotationBody", "annotationCompleted"]) {
            var item = control(e.contentItem, name); verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            item.forceActiveFocus(); tryCompare(item, "activeFocus", true); wait(30)
            var point = item.mapToItem(e.contentItem, 0, 0)
            verify(point.y >= -1 && point.y + item.height <= e.contentItem.height + 1, name + "未滚入可见区域")
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-annotation-editor.png").saved)
        verify(projectController.renameEditSequence(snapshot(), "外部修改")); verify(e.stale)
        verify(!control(e.footer, "saveSequenceAnnotation").enabled); compare(items().length, 0)
        compare(control(e.contentItem, "annotationTitle").text, "核对停顿 <test>")
        keyClick(Qt.Key_Escape); tryCompare(e, "visible", false)
        verify(!control(d.contentItem, "addSequenceAnnotation").enabled)
        control(d.contentItem, "refreshSequenceAnnotations").clicked(); verify(!d.stale)
    }
    function test_locateWithActualPlaybackAndEmptyRange() {
        if (!sequencePlaybackAvailable || !sequenceProbeAvailable) skip("本机未配置实际媒体工作进程")
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio", localWaveFixture, "audio_other"))
        var m = manager()
        control(m.contentItem, "addSequenceSource_" + m.sequence.audioTracks[0].id).clicked()
        var source = findChild(appWindow, "sequenceSourceDialog"); tryCompare(source, "opened", true)
        control(source.footer, "confirmSequenceSource").clicked(); tryCompare(sequenceSourceController, "busy", false, 15000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        var d = annotations(m), e = editor(d); fill(e, 5); save(e)
        var content = JSON.stringify(snapshot().sequence), id = items()[0].id
        control(d.contentItem, "locateAnnotation_" + id).clicked()
        var preview = findChild(appWindow, "sequencePreviewDialog"); tryCompare(preview, "opened", true)
        compare(control(preview.contentItem, "sequencePreviewFirst").text, "5")
        verify(preview.previewPlan.ready, preview.previewPlan.error); compare(preview.previewPlan.firstFrame, 5)
        verify(!sequencePreviewController.busy)
        control(preview.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 30000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(JSON.stringify(snapshot().sequence), content); preview.close()
        d = annotations(m); control(d.contentItem, "editAnnotation_" + id).clicked(); tryCompare(e, "opened", true)
        control(e.contentItem, "annotationPosition").text = "1000"; save(e)
        control(d.contentItem, "locateAnnotation_" + id).clicked(); tryCompare(preview, "opened", true)
        compare(control(preview.contentItem, "sequencePreviewFirst").text, "1000")
        verify(!preview.previewPlan.ready); verify(!sequencePreviewController.busy)
    }
    function test_keyboardListNavigation() {
        for (var i = 0; i < 8; ++i) verify(projectController.saveEditSequenceAnnotation(snapshot(), "", {
            kind:"note", title:"注释 " + i, body:"多项列表的键盘定位", position:String(i), mode:"frames", completed:false
        }), projectController.errorMessage)
        var m = manager(), d = annotations(m), list = control(d.contentItem, "sequenceAnnotationsList")
        list.forceActiveFocus(); tryCompare(list, "activeFocus", true)
        list.currentIndex = 0
        for (var n = 0; n < 7; ++n) keyClick(Qt.Key_Down)
        compare(list.currentIndex, 7)
        tryVerify(function() { return list.currentItem && list.currentItem.y >= list.contentY - 1
            && list.currentItem.y + list.currentItem.height <= list.contentY + list.height + 1 })
        keyClick(Qt.Key_Return)
        var e = findChild(appWindow, "sequenceAnnotationDialog"); tryCompare(e, "opened", true)
        compare(control(e.contentItem, "annotationTitle").text, "注释 7")
        keyClick(Qt.Key_Escape); tryCompare(e, "visible", false)
    }
}
