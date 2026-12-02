import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "ProjectDuplicateWorkflow"
    when: windowShown
    property var appWindow: null
    property string source: ""
    Component {
        id: windowComponent
        ApplicationWindow {
            visible: true
            width: 900
            height: 620
            SceneForgeApp.ProjectDuplicateDialog { projects: projectController }
        }
    }
    Component {
        id: mainComponent
        SceneForgeApp.Main { visible: true; width: 900; height: 620 }
    }
    function init() {
        failOnWarning(/file:.*ProjectDuplicateDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/duplicate-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("作品复制界面", "保留的创意"))
        source = projectController.currentProjectPath
        verify(projectController.closeProject())
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        projectController.cancelProjectDuplicate()
        tryCompare(projectController, "projectDuplicateBusy", false, 10000)
        if (projectController.hasOpenProject) verify(projectController.closeProject())
        appWindow.destroy()
        appWindow = null
    }
    function test_keyboardCancelAndRetry() {
        var dialog = findChild(appWindow, "duplicateProjectDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        dialog.showProject(source)
        verify(dialog.running)
        keyClick(Qt.Key_Escape)
        tryCompare(projectController, "projectDuplicateBusy", false, 10000)
        compare(projectController.projectDuplicateStatus.state, "cancelled")
        verify(dialog.visible)
        compare(projectController.projects.length, 1)
        var retry = findChild(dialog, "retryProjectDuplicate")
        for (var i = 0; i < 12 && !retry.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(retry.activeFocus && retry.visible)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".duplicate-cancelled.png")
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", false, 10000)
        compare(projectController.projectDuplicateStatus.state, "completed")
        compare(projectController.projects.length, 2)
        verify(projectController.projects[0].id !== projectController.projects[1].id)
    }
    function test_dialogCloseCancelsAndDoesNotReopen() {
        var dialog = findChild(appWindow, "duplicateProjectDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        dialog.showProject(source)
        dialog.close()
        tryCompare(projectController, "projectDuplicateBusy", false, 10000)
        compare(projectController.projectDuplicateStatus.state, "cancelled")
        verify(!dialog.visible)
        compare(projectController.projects.length, 1)
    }
    function test_failureShowsErrorAndCanRetry() {
        var dialog = findChild(appWindow, "duplicateProjectDialog")
        dialog.showProject(source + "/missing")
        tryCompare(projectController, "projectDuplicateBusy", false, 10000)
        compare(projectController.projectDuplicateStatus.state, "failed")
        verify(dialog.visible && !!dialog.task.error)
        compare(projectController.projects.length, 1)
        dialog.selectedProjectPath = source
        findChild(dialog, "retryProjectDuplicate").clicked()
        tryCompare(dialog, "visible", false, 10000)
        compare(projectController.projectDuplicateStatus.state, "completed")
        compare(projectController.projects.length, 2)
    }
    function test_mainWindowCloseWaitsForCancellation() {
        appWindow.destroy()
        appWindow = mainComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
        var dialog = findChild(appWindow, "duplicateProjectDialog")
        dialog.showProject(source)
        appWindow.close()
        verify(appWindow.visible)
        tryCompare(projectController, "projectDuplicateBusy", false, 10000)
        compare(projectController.projectDuplicateStatus.state, "cancelled")
        verify(appWindow.visible && dialog.visible)
        compare(projectController.projects.length, 1)
    }
}
