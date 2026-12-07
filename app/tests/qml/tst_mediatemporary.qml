import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "MediaTemporaryCleanupWorkflow"
    when: windowShown
    property var appWindow: null
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 1100; height: 820 } }
    function control(item,name) {
        var found=findChild(item,name)
        if(found) return found
        if(item.objectName===name) return item
        for(var child of (item.children||[])) { found=control(child,name); if(found) return found }
        return null
    }
    function init() {
        failOnWarning(/file:.*MediaTemporary.*qml/)
        appWindow=mainComponent.createObject(null); verify(appWindow!==null)
        appWindow.requestActivate(); tryCompare(appWindow,"active",true)
    }
    function cleanup() {
        mediaTemporaryCleanupController.cancel(); tryCompare(mediaTemporaryCleanupController,"busy",false,10000)
        appWindow.destroy(); appWindow=null
    }
    function openDialog() {
        control(appWindow.contentItem,"openMaintenanceMenu").clicked()
        var item=findChild(appWindow,"openMediaTemporaryCleanup"); verify(!!item); item.triggered()
        var dialog=findChild(appWindow,"mediaTemporaryCleanupDialog"); tryCompare(dialog,"opened",true)
        return dialog
    }
    function test_entryResultsKeyboardAndScale() {
        var dialog=openDialog()
        control(dialog.contentItem,"startMediaCleanup").clicked()
        tryCompare(mediaTemporaryCleanupController,"busy",false,10000)
        verify(mediaTemporaryCleanupController.report.complete,mediaTemporaryCleanupController.message)
        compare(mediaTemporaryCleanupController.report.removed,0)
        verify(control(dialog.contentItem,"mediaCleanupReport").text.indexOf("回收 0")>=0)
        for(var name of ["mediaCleanupScope","startMediaCleanup","closeMediaCleanup"]) {
            var state=accessibilityTestProbe.accessibleState(control(dialog.contentItem,name))
            verify(state.name.length>0&&state.focusable,name)
        }
        appWindow.width=820; appWindow.height=620
        var target=control(dialog.contentItem,"closeMediaCleanup"); target.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(target,"activeFocus",true); wait(100)
        var point=target.mapToItem(dialog.contentItem,0,0)
        verify(point.y>=0&&point.y+target.height<=dialog.contentItem.height+1)
        appWindow.width=1100; appWindow.height=820; waitForRendering(appWindow.contentItem)
        var capture=accessibilityTestProbe.captureWindow(appWindow,documentImportScreenshotPath+".media-cleanup.png")
        verify(capture.saved); compare(capture.width,Math.round(appWindow.width*capture.ratio))
        keyClick(Qt.Key_Escape); tryCompare(dialog,"visible",false)
    }
    function test_closeApplicationRequestsCancellation() {
        var dialog=openDialog()
        control(dialog.contentItem,"startMediaCleanup").clicked(); verify(mediaTemporaryCleanupController.busy)
        appWindow.close(); verify(appWindow.visible)
        tryCompare(mediaTemporaryCleanupController,"busy",false,10000)
        verify(dialog.visible)
    }
}
