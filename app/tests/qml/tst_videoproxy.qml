import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "VideoProxyWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1024; height: 768 } }
    function control(item, name) {
        var found = findChild(item, name)
        if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function init() {
        failOnWarning(/file:.*VideoProxyDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/video-proxy-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("视频代理", "", "series")); verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        videoProxyController.cancel(); tryCompare(videoProxyController, "busy", false, 15000); videoProxyController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 15000); sequenceSourceController.clearReview()
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 15000); sequencePreviewController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null; projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function manager() {
        control(appWindow.contentItem, "openSequenceManager").clicked()
        var result = findChild(appWindow, "sequenceManagerDialog"); tryCompare(result, "opened", true); return result
    }
    function openProxy() {
        var m = manager(); control(m.contentItem, "openVideoProxies").clicked()
        var dialog = findChild(appWindow, "videoProxyDialog"); tryCompare(dialog, "opened", true); return dialog
    }
    function check(dialog) {
        control(dialog.contentItem, "inspectVideoProxy").clicked()
        tryCompare(videoProxyController, "busy", false, 30000)
        compare(videoProxyController.status, "review", videoProxyController.message)
    }
    function test_planConfirmGenerateReopenAndStale() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localRec709VideoFixture, "video_reference"))
        var baseline = JSON.stringify(snapshot()), dialog = openProxy()
        check(dialog); compare(videoProxyController.report.state, "missing"); compare(dialog.selectedStream, 0)
        compare(JSON.stringify(snapshot()), baseline)
        var consent = control(dialog.contentItem, "confirmVideoProxyPlan"), generate = control(dialog.contentItem, "generateVideoProxy")
        verify(!generate.enabled); consent.checked = true; verify(generate.enabled)
        var size = control(dialog.contentItem, "videoProxyDimension"); size.currentIndex = 0; size.activated(0)
        compare(videoProxyController.status, "idle"); verify(!consent.checked); verify(!generate.enabled)
        check(dialog); consent.checked = true; generate.clicked()
        verify(videoProxyController.busy); verify(!size.enabled)
        tryCompare(videoProxyController, "busy", false, 30000)
        compare(videoProxyController.status, "review", videoProxyController.message); compare(videoProxyController.report.state, "ready")
        verify(!consent.checked); compare(JSON.stringify(snapshot()), baseline)
        verify(videoProxyController.report.currentProxy.indexOf("160 × 120") >= 0)
        var close = control(dialog.footer, "closeVideoProxy"); close.clicked(); tryCompare(dialog, "visible", false)
        var m = findChild(appWindow, "sequenceManagerDialog"); control(m.contentItem, "openVideoProxies").clicked(); tryCompare(dialog, "opened", true)
        check(dialog); compare(videoProxyController.report.state, "ready")
        appWindow.height = 620
        for (var name of ["videoProxyAsset", "videoProxyStream", "videoProxyDimension", "inspectVideoProxy", "confirmVideoProxyPlan"]) {
            var item = control(dialog.contentItem, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0)
        }
        consent.forceActiveFocus(); consent.checked = true; keyClick(Qt.Key_Tab); tryCompare(generate, "activeFocus", true)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".video-proxy.png").saved)
        verify(projectController.renameEditSequence(snapshot(), "新版本名"))
        compare(videoProxyController.status, "stale"); verify(!generate.enabled); verify(!control(dialog.contentItem, "inspectVideoProxy").enabled)
        m.close(); tryCompare(dialog, "visible", false); compare(videoProxyController.status, "idle")
    }
    function test_emptyCancelUnknownAndClosedWindow() {
        var dialog = openProxy(); compare(dialog.availableAssets.length, 0); verify(!control(dialog.contentItem, "inspectVideoProxy").enabled)
        dialog.close()
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localVideoTimingFixture, "video_reference"))
        var m = findChild(appWindow, "sequenceManagerDialog"); m.refresh(version); control(m.contentItem, "openVideoProxies").clicked()
        tryCompare(dialog, "opened", true)
        control(dialog.contentItem, "inspectVideoProxy").clicked(); control(dialog.footer, "cancelVideoProxy").clicked()
        tryCompare(videoProxyController, "busy", false, 15000); compare(videoProxyController.status, "cancelled")
        control(dialog.contentItem, "inspectVideoProxy").clicked(); tryCompare(videoProxyController, "busy", false, 30000)
        compare(videoProxyController.status, "failed"); verify(videoProxyController.message.length > 0); verify(!control(dialog.contentItem, "generateVideoProxy").enabled)
        control(dialog.contentItem, "inspectVideoProxy").clicked(); dialog.close()
        tryCompare(videoProxyController, "busy", false, 15000); compare(videoProxyController.status, "idle"); compare(JSON.stringify(videoProxyController.report), "{}")
    }
    function test_proxyPlaybackAndOriginalSwitch() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localRec709VideoFixture, "video_reference"))
        var before = snapshot(), track = before.sequence.videoTracks[0].id
        verify(sequenceSourceController.add(before, track, sequenceSourceController.choices(before, "video")[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 15000); compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        var baseline = JSON.stringify(snapshot()), proxy = openProxy(); check(proxy)
        control(proxy.contentItem, "confirmVideoProxyPlan").checked = true; control(proxy.contentItem, "generateVideoProxy").clicked()
        tryCompare(videoProxyController, "busy", false, 30000); compare(videoProxyController.report.state, "ready", videoProxyController.message)
        proxy.close(); var m = findChild(appWindow, "sequenceManagerDialog")
        control(m.contentItem, "openSequencePreview").clicked()
        var preview = findChild(appWindow, "sequencePreviewDialog"); tryCompare(preview, "opened", true)
        var choice = control(preview.contentItem, "sequencePreviewVideoProxies"); verify(!choice.checked)
        control(preview.contentItem, "sequencePreviewLast").text = "5"; choice.checked = true; choice.toggled()
        control(preview.footer, "startSequencePreview").clicked(); verify(!choice.enabled)
        tryCompare(sequencePreviewController, "busy", false, 45000); compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.videoSourceMode, "proxy"); compare(sequencePreviewController.report.videoProxies.length, 1)
        compare(JSON.stringify(snapshot()), baseline)
        choice.forceActiveFocus(); tryCompare(choice, "activeFocus", true); verify(accessibilityTestProbe.accessibleState(choice).name.length > 0)
        keyClick(Qt.Key_Space); verify(!choice.checked); compare(sequencePreviewController.status, "idle"); verify(!sequencePreviewController.frameAvailable)
        control(preview.footer, "startSequencePreview").clicked(); tryCompare(sequencePreviewController, "busy", false, 45000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        compare(sequencePreviewController.report.videoSourceMode, "original"); compare(sequencePreviewController.report.videoProxies.length, 0)
        compare(sequencePreviewController.report.playedSamples, 9600); compare(JSON.stringify(snapshot()), baseline)
        preview.close(); verify(projectController.closeProject()); verify(projectController.openProject(before.root))
    }
    function test_cleanupConfirmationAndRecovery() {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", localRec709VideoFixture, "video_reference"))
        var baseline = JSON.stringify(snapshot()), dialog = openProxy()
        for (var index = 0; index < 2; ++index) {
            check(dialog); control(dialog.contentItem, "confirmVideoProxyPlan").checked = true
            control(dialog.contentItem, "generateVideoProxy").clicked(); tryCompare(videoProxyController, "busy", false, 30000)
            compare(videoProxyController.report.state, "ready", videoProxyController.message)
        }
        var inspect = control(dialog.contentItem, "inspectVideoProxyCleanup")
        inspect.clicked(); tryCompare(videoProxyController, "busy", false, 15000)
        compare(videoProxyController.status, "cleanup_review", videoProxyController.message)
        compare(videoProxyController.report.entries, 1); verify(videoProxyController.report.bytes > 0)
        var consent = control(dialog.contentItem, "confirmVideoProxyCleanup"), clean = control(dialog.contentItem, "cleanVideoProxies")
        verify(!clean.enabled); consent.forceActiveFocus(); tryCompare(consent, "activeFocus", true)
        verify(accessibilityTestProbe.accessibleState(consent).name.length > 0)
        keyClick(Qt.Key_Space); verify(consent.checked); keyClick(Qt.Key_Tab); tryCompare(clean, "activeFocus", true)
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".video-proxy-cleanup.png").saved)
        keyClick(Qt.Key_Space); tryCompare(videoProxyController, "busy", false, 15000)
        compare(videoProxyController.status, "cleanup_completed", videoProxyController.message)
        compare(videoProxyController.report.removedFiles, 2); verify(videoProxyController.report.removedBytes > 0)
        compare(JSON.stringify(snapshot()), baseline)
        check(dialog); compare(videoProxyController.report.state, "ready")
        inspect.clicked(); tryCompare(videoProxyController, "busy", false, 15000)
        compare(videoProxyController.status, "cleanup_review"); compare(videoProxyController.report.entries, 0)
        verify(!consent.enabled); verify(!clean.enabled)
        verify(projectController.renameEditSequence(snapshot(), "新修订"))
        verify(!inspect.enabled); verify(!clean.enabled)
    }
}
