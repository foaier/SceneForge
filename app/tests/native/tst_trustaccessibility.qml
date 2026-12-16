import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "WindowsTrustAccessibility"
    when: windowShown
    property var appWindow: null
    Component { id: main; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function init() {
        failOnWarning(/Binding loop|ReferenceError|TypeError/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/native-trust-" + Date.now()))
        verify(projectController.createProject("来源辅助技术验证", "", "series"))
        appWindow = main.createObject(null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        tryCompare(nativeAccessibilityProbe, "running", false, 22000)
        appWindow.destroy(); appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function readControl(item, role, readOnly) {
        item.forceActiveFocus(Qt.TabFocusReason); tryCompare(item, "activeFocus", true); wait(1500)
        var state = accessibilityTestProbe.accessibleState(item)
        verify(state.name.length > 0)
        verify(nativeAccessibilityProbe.start([{name: state.name, role: role}]))
        tryCompare(nativeAccessibilityProbe, "running", false, 22000)
        compare(nativeAccessibilityProbe.error, "")
        var actual = nativeAccessibilityProbe.results[0]
        verify(actual.enabled && actual.focusable && !actual.offscreen)
        if (readOnly !== undefined) compare(actual.readOnly, readOnly)
        keyClick(Qt.Key_Tab); verify(!item.activeFocus)
    }
    function closeWithKeyboard(dialog) {
        keyClick(Qt.Key_Escape); wait(50)
        // A composing IME or an open combo popup consumes the first Escape.
        if (dialog.visible) keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
    function test_rightsRiskPrivacyThroughWindowsProvider() {
        findChild(appWindow, "openTrustRights").triggered()
        var dialog = findChild(appWindow, "trustRightsDialog"); tryCompare(dialog, "opened", true)
        readControl(findChild(dialog.contentItem, "trustAssetChoice"), "ControlType.ComboBox")
        readControl(findChild(dialog.contentItem, "trustRightsStatus"), "ControlType.ComboBox")
        readControl(findChild(dialog.contentItem, "trustOrigin"), "ControlType.ComboBox")
        readControl(findChild(dialog.contentItem, "trustField_owner"), "ControlType.Edit", false)
        readControl(findChild(dialog.contentItem, "trustField_generatedAt"), "ControlType.Edit", false)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".native-trust-rights.png")
        closeWithKeyboard(dialog)

        findChild(appWindow, "openTrustRisk").triggered()
        dialog = findChild(appWindow, "trustRiskDialog"); tryCompare(dialog, "opened", true)
        findChild(dialog.contentItem, "riskAddRule").clicked()
        readControl(findChild(dialog.contentItem, "riskPattern"), "ControlType.Edit", false)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".native-trust-risk.png")
        closeWithKeyboard(dialog)

        var task = projectController.prepareAiTask({operation: "story_development", targetType: "project", targetId: projectController.currentProjectId,
            serviceId: "native-privacy-fixture", serviceName: "辅助技术样例", endpoint: "https://provider.example/v1", model: "fixture",
            requestText: "本机样例，未发送", contextManifestJson: "{}"})
        verify(task.length > 0 && projectController.cancelAiTask(task))
        findChild(appWindow, "openPrivacyRecords").triggered()
        dialog = findChild(appWindow, "privacyRecordsDialog"); tryCompare(dialog, "opened", true)
        findChild(dialog.contentItem, "privacyInspect_" + task).clicked()
        readControl(findChild(dialog.contentItem, "privacyRequestText"), "ControlType.Edit", true)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".native-trust-privacy.png")
        closeWithKeyboard(dialog)
    }
}
