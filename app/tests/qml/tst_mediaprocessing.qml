import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "MediaProcessingWorkflow"
    when: windowShown
    property var appWindow: null
    property string testLibraryRoot: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1024; height: 760 } }

    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item && item.objectName === name) return item
        for (var child of (item ? item.children || [] : [])) { found = control(child, name); if (found) return found }
        return null
    }
    function pathOf(url) { return url.toString().replace(/^file:\/\//, "").replace(/^\//, "").replace(/%20/g, " ") }

    function init() {
        failOnWarning(/file:.*(?:MediaProcessing|MediaSupport|SequenceManagerDialog).*qml/)
        testLibraryRoot = documentExportDirectory + "/media-processing-" + Date.now() + "-" + Math.random()
        verify(projectController.setLibraryRoot(testLibraryRoot))
        verify(projectController.createProject("独立媒体处理", "", "series"))
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        mediaProcessingController.cancel(); tryCompare(mediaProcessingController, "busy", false, 30000); mediaProcessingController.reset()
        if (appWindow) appWindow.destroy(); appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000); verify(projectController.closeProject())
    }
    function test_mediaProcessingDialogAndQualityAcknowledgement() {
        var manager = findChild(appWindow, "sequenceManagerDialog"); manager.showManager(""); tryCompare(manager, "opened", true)
        var support = findChild(appWindow, "mediaSupportDialog"); support.showSupport(projectController.editSequenceSnapshot(), ""); tryCompare(support, "opened", true)
        var open = control(support.contentItem, "openMediaProcessing"); verify(open); open.clicked()
        var dialog = findChild(appWindow, "mediaProcessingDialog"); tryCompare(dialog, "opened", true)
        verify(control(dialog.contentItem, "mediaProcessingOperation")); verify(control(dialog.contentItem, "mediaProcessingFormat"))
        verify(control(dialog.contentItem, "mediaProcessingOrientation")); verify(control(dialog.contentItem, "mediaProcessingFrameRate"))
        verify(control(dialog.contentItem, "mediaProcessingChannels")); verify(control(dialog.contentItem, "acknowledgeMediaProcessing"))
        dialog.sourceFiles = [localRec709VideoFixture]; dialog.outputDirectory = testLibraryRoot
        var prepare = control(dialog.contentItem, "prepareMediaProcessing")
        verify(prepare.enabled); prepare.clicked(); verify(mediaProcessingController.prepared)
        var format = control(dialog.contentItem, "mediaProcessingFormat")
        format.currentIndex = 1; verify(!mediaProcessingController.prepared); verify(!mediaProcessingController.acknowledged)
        format.currentIndex = 0; prepare.clicked(); verify(mediaProcessingController.prepared)
        verify(mediaProcessingController.acknowledged === false); verify(mediaProcessingController.start() === false)
        mediaProcessingController.setAcknowledged(true); verify(mediaProcessingController.start())
        tryCompare(mediaProcessingController, "busy", false, 90000); compare(mediaProcessingController.status, "completed", mediaProcessingController.message)
        verify(mediaProcessingController.rows.length === 1 && mediaProcessingController.rows[0].state === "completed")
    }
}
