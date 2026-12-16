import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "PrivacyRecordsWorkflow"
    when: windowShown
    property var appWindow: null
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1000; height: 760 } }
    function init() {
        failOnWarning(/PrivacyRecordsDialog/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/privacy-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("发送记录", "保留正式正文", "series"))
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function prepare() {
        var id = projectController.prepareAiTask({operation: "story_development", targetType: "project", targetId: projectController.currentProjectId,
            serviceId: "privacy-fixture", serviceName: "外发记录样例服务", endpoint: "https://provider.example/v1", model: "fixture",
            requestText: "仅为自动化样例；未实际发送", systemInstruction: "样例指令",
            contextManifestJson: JSON.stringify({networkScope: "external", sources: [{type: "project", title: "所选作品片段", id: projectController.currentProjectId}], dataHandlingNote: "保存期限未知；服务端删除渠道未知"})})
        verify(id.length > 0, projectController.errorMessage); return id
    }
    function openManager() {
        findChild(appWindow, "openPrivacyRecords").triggered()
        var dialog = findChild(appWindow, "privacyRecordsDialog"); tryCompare(dialog, "opened", true); return dialog
    }
    function test_scopeAndExplicitLocalCleanup() {
        var task = prepare(); verify(projectController.cancelAiTask(task))
        var before = JSON.stringify(projectController.currentProjectStory), dialog = openManager()
        findChild(dialog.contentItem, "privacyInspect_" + task).clicked()
        verify(findChild(dialog.contentItem, "privacyRequestText").text.indexOf("未实际发送") >= 0)
        var select = findChild(dialog.contentItem, "privacySelect_" + task); select.checked = true; select.toggled()
        findChild(dialog.contentItem, "privacyPreviewCleanup").clicked(); verify(dialog.cleanupPreview.ready, dialog.localError)
        verify(dialog.cleanupPreview.notice.indexOf("不会删除第三方") >= 0)
        var clear = findChild(dialog.contentItem, "privacyClearRecords"); verify(!clear.enabled)
        var consent = findChild(dialog.contentItem, "privacyCleanupConsent"); consent.checked = true
        verify(clear.enabled); clear.clicked(); compare(dialog.records.length, 0)
        compare(JSON.stringify(projectController.currentProjectStory), before)
    }
    function test_pendingAndChangedScopeRejected() {
        var task = prepare(), dialog = openManager()
        dialog.choose(task, true); findChild(dialog.contentItem, "privacyPreviewCleanup").clicked()
        verify(!dialog.cleanupPreview.ready && dialog.localError.length > 0)
        verify(projectController.cancelAiTask(task)); dialog.refresh(); dialog.choose(task, true)
        findChild(dialog.contentItem, "privacyPreviewCleanup").clicked(); verify(dialog.cleanupPreview.ready)
        findChild(dialog.contentItem, "privacyCleanupConsent").checked = true
        prepare()
        verify(!findChild(dialog.contentItem, "privacyClearRecords").enabled)
        compare(projectController.externalSendRecords.length, 2)
    }
    function test_keyboardAndNames() {
        var task = prepare(); verify(projectController.cancelAiTask(task))
        var dialog = openManager(); appWindow.width = 900; appWindow.height = 620
        findChild(dialog.contentItem, "privacyInspect_" + task).clicked()
        var request = findChild(dialog.contentItem, "privacyRequestText")
        verify(accessibilityTestProbe.accessibleState(request).name.length > 0)
        request.forceActiveFocus(Qt.TabFocusReason); wait(120); keyClick(Qt.Key_Tab); verify(!request.activeFocus)
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".privacy-records.png")
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
    }
}
