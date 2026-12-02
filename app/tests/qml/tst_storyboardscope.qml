import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "StoryboardScopeWorkflow"
    when: windowShown
    property var appWindow: null
    property string sceneId: ""
    property string shotId: ""
    property string secondShotId: ""
    property string episodeId: ""
    property string otherEpisodeId: ""
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function findVisual(item, name) {
        if (item.objectName === name) return item
        if (!item.children) return null
        for (var i = 0; i < item.children.length; ++i) {
            var found = findVisual(item.children[i], name)
            if (found) return found
        }
        return null
    }
    function reveal(item) {
        var viewport = findChild(appWindow, "projectPageScroll").contentItem
        var point = item.mapToItem(viewport.contentItem, 0, 0)
        viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, point.y - 24))
    }
    function activate(item) {
        verify(item !== null)
        reveal(item)
        item.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(item, "activeFocus", true)
        keyClick(Qt.Key_Space)
    }
    function select(combo, index) {
        activate(combo)
        keyClick(Qt.Key_Home)
        for (var i = 0; i < index; ++i) keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Return)
        tryCompare(combo, "currentIndex", index)
    }
    function controls() { return findChild(appWindow, "storyboardCheckControls") }
    function chooseScope(index) { select(findChild(controls(), "storyboardCheckScope"), index) }
    function chooseTarget(index) { select(findChild(controls(), "storyboardCheckTarget"), index) }
    function run() { activate(findChild(controls(), "runStoryboardCheck")) }
    function init() {
        failOnWarning(/file:.*Storyboard(CheckControls|DurationReport).qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/scope-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("局部复查", "", "series"))
        episodeId = projectController.currentEpisodeId
        verify(projectController.createScene())
        sceneId = projectController.scenes[0].id
        verify(projectController.updateSceneQualityFields(sceneId, "寻找线索", "门上锁", "10"))
        verify(projectController.createShot(sceneId))
        shotId = projectController.shots[0].id
        verify(projectController.createShot(sceneId))
        secondShotId = projectController.shots[1].id
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[1].id))
        verify(projectController.createEpisode("另一集"))
        otherEpisodeId = projectController.currentEpisodeId
        verify(projectController.createScene())
        verify(projectController.selectEpisode(episodeId))
        appWindow = mainComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function test_keyboardSelectSingleShot() {
        chooseScope(3)
        var button = findChild(controls(), "runStoryboardCheck")
        verify(!button.enabled)
        chooseTarget(1)
        for (var i = 0; i < 6 && !button.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(button.activeFocus)
        keyClick(Qt.Key_Space)
        compare(projectController.qualityReport.scope.type, "shot")
        compare(projectController.qualityReport.scope.targetId, shotId)
        verify(projectController.qualityReport.projectEstimate === undefined)
        var episode = projectController.qualityReport.storyboard.episodes[0]
        compare(episode.summaryAvailable, false)
        compare(episode.scenes.length, 0)
        compare(episode.shots.length, 1)
        for (var item of projectController.qualityReport.findings) compare(item.shotId, shotId)
        var scopeLabel = findChild(appWindow, "storyboardReportScope")
        verify(scopeLabel.text.indexOf("镜头 1") >= 0)
        reveal(controls())
        wait(80)
        verify(scopeLabel.contentWidth <= scopeLabel.width + 1)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".storyboard-scope.png")
    }
    function test_sceneEpisodeAndWholeProject() {
        chooseScope(2)
        chooseTarget(1)
        run()
        compare(projectController.qualityReport.scope.targetId, sceneId)
        var summary = projectController.qualityReport.storyboard.episodes[0]
        compare(summary.summaryAvailable, false)
        compare(summary.scenes.length, 1)
        compare(summary.scenes[0].shotCount, 2)
        verify(findVisual(appWindow.contentItem, "storyboardEpisode_" + episodeId).text.indexOf("目标") < 0)
        chooseScope(1)
        run()
        compare(projectController.qualityReport.scope.type, "episode")
        compare(projectController.qualityReport.storyboard.episodes.length, 1)
        compare(projectController.qualityReport.storyboard.episodes[0].shotCount, 3)
        chooseScope(0)
        run()
        compare(projectController.qualityReport.scope.type, "project")
        compare(projectController.qualityReport.storyboard.episodes.length, 2)
        activate(findChild(appWindow, "runQualityCheckButton"))
        compare(projectController.qualityReport.kind, "combined")
        verify(projectController.qualityReport.projectEstimate !== undefined)
    }
    function test_reviewKeepsScopeAcrossEpisodeSwitch() {
        chooseScope(3)
        chooseTarget(1)
        run()
        // 复核后列表会重排，先取稳定 ID，不能持有随模型更新的对象包装。
        var findingId = projectController.qualityReport.findings.find(item => item.code === "shot_subject_missing").id
        verify(projectController.selectEpisode(otherEpisodeId))
        tryCompare(controls(), "selectedTargetId", "")
        verify(!findChild(controls(), "runStoryboardCheck").enabled)
        activate(findVisual(appWindow.contentItem, "ignoreQuality_" + findingId))
        compare(projectController.qualityReport.scope.targetId, shotId)
        compare(projectController.qualityReport.scope.episodeId, episodeId)
        compare(projectController.currentEpisodeId, otherEpisodeId)
        compare(projectController.qualityReport.findings.find(item => item.id === findingId).status, "ignored")
        chooseScope(1)
        run()
        compare(projectController.qualityReport.scope.targetId, otherEpisodeId)
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        tryCompare(controls(), "scopeType", "project")
        compare(controls().selectedTargetId, "")
        compare(projectController.qualityReport.findings, undefined)
    }
    function test_reorderAndDeletedSelection() {
        chooseScope(3)
        chooseTarget(2)
        compare(controls().selectedTargetId, secondShotId)
        verify(projectController.moveShot(secondShotId, -1))
        compare(controls().selectedTargetId, secondShotId)
        tryCompare(findChild(controls(), "storyboardCheckTarget"), "currentIndex", 1)
        run()
        compare(projectController.qualityReport.scope.targetId, secondShotId)
        verify(projectController.removeShot(secondShotId))
        compare(projectController.qualityReport.findings, undefined)
        verify(!findChild(controls(), "runStoryboardCheck").enabled)
        tryCompare(findChild(controls(), "storyboardCheckTarget"), "currentIndex", 0)
        chooseTarget(1)
        run()
        compare(projectController.qualityReport.scope.targetId, shotId)
    }
}
