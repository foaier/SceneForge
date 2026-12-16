import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "TrustRiskWorkflow"
    when: windowShown
    property var appWindow: null
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1000; height: 760 } }
    function init() {
        failOnWarning(/TrustRiskDialog/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/risk-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("风险规则测试", "", "series"))
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) appWindow.destroy(); appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function test_rulesReviewAndStaleState() {
        findChild(appWindow, "openTrustRisk").triggered()
        var dialog = findChild(appWindow, "trustRiskDialog"); tryCompare(dialog, "opened", true)
        findChild(dialog.contentItem, "riskAddRule").clicked()
        dialog.edit("pattern", "风险规则测试"); dialog.edit("kinds", ["project"])
        findChild(dialog.contentItem, "riskSaveRules").clicked(); compare(dialog.localError, "")
        findChild(dialog.contentItem, "riskRun").clicked(); compare(dialog.localError, ""); verify(dialog.workspace.current)
        var finding = dialog.workspace.report.findings.find(item => item.classification === "rule_match")
        verify(!!finding)
        dialog.decide(finding.id, "ignored", "用户保留创作设定"); compare(dialog.localError, "")
        verify(dialog.workspace.report.findings.some(item => item.status === "ignored"))
        verify(dialog.history.length >= 3)
        var field = findChild(dialog.contentItem, "riskPattern"), state = accessibilityTestProbe.accessibleState(field)
        verify(state.name.length > 0)
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
    }
}
