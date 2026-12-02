import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "StoryboardAnalysisWorkflow"
    when: windowShown
    property var appWindow: null
    property string firstShot: ""
    property string sceneId: ""
    property string episodeId: ""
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
    function finding(code, shot) {
        return projectController.qualityReport.findings.find(function(item) {
            return item.code === code && (!shot || item.shotId === shot)
        })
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
    function runCheck() {
        activate(findChild(appWindow, "runQualityCheckButton"))
        verify(projectController.qualityReport.storyboard !== undefined)
    }
    function init() {
        failOnWarning(/file:.*StoryboardDurationReport.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/board-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("时长规划", "", "series"))
        episodeId = projectController.currentEpisodeId
        verify(projectController.updateEpisodeField("targetDuration", "10-12 秒"))
        verify(projectController.createScene())
        sceneId = projectController.scenes[0].id
        verify(projectController.updateSceneQualityFields(sceneId, "寻找旧钟", "门被锁住", "10"))
        verify(projectController.createShot(sceneId))
        firstShot = projectController.shots[0].id
        var snapshot = projectController.shots[0]
        var design = Object.assign({}, snapshot.design)
        design.durationSeconds = 3.5
        verify(projectController.updateShotDesign(projectController.currentProjectId, episodeId, snapshot, "旧钟静止", design))
        verify(projectController.createShot(sceneId))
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
    function test_incompleteSummaryAndSmallWindow() {
        var before = JSON.stringify(projectController.shots)
        runCheck()
        var summary = projectController.qualityReport.storyboard.episodes[0]
        compare(summary.knownSeconds, 3.5)
        compare(summary.state, "incomplete")
        var scene = findVisual(appWindow.contentItem, "storyboardScene_" + sceneId)
        verify(scene !== null && scene.text.indexOf("时长待决定") >= 0)
        var panel = findChild(appWindow, "storyboardDurationReport")
        reveal(panel)
        wait(80)
        verify(panel.width > 400 && panel.width < appWindow.width)
        verify(scene.contentWidth <= scene.width + 1)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".storyboard-duration.png")
        compare(JSON.stringify(projectController.shots), before)
    }
    function test_ignorePersistsAndEditInvalidates() {
        runCheck()
        var item = finding("shot_subject_missing", firstShot)
        activate(findVisual(appWindow.contentItem, "ignoreQuality_" + item.id))
        compare(finding("shot_subject_missing", firstShot).status, "ignored")
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        runCheck()
        compare(finding("shot_subject_missing", firstShot).status, "ignored")
        verify(projectController.updateShot(firstShot, "新的镜头标题", "新的画面依据"))
        compare(projectController.qualityReport.findings, undefined)
        verify(!projectController.setQualityFindingStatus(item.id, "addressed"))
        runCheck()
        compare(finding("shot_subject_missing", firstShot).status, "")
    }
    function test_editShotInOtherEpisode() {
        verify(projectController.createEpisode("第二集"))
        verify(projectController.currentEpisodeId !== episodeId)
        runCheck()
        var item = finding("shot_subject_missing", firstShot)
        activate(findVisual(appWindow.contentItem, "openQualityShot_" + item.id))
        var dialog = findChild(appWindow, "shotDesignDialog")
        tryCompare(dialog, "opened", true)
        compare(projectController.currentEpisodeId, episodeId)
        compare(dialog.baseline.id, firstShot)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
    function test_changeSceneWithKeyboard() {
        verify(!projectController.setShotScene(firstShot, ""))
        verify(projectController.createScene())
        var otherScene = projectController.scenes[1].id
        // 复用定位分支验证稳定 ID 到镜头卡片的焦点与滚动。
        appWindow.openQualityShot({episodeId: episodeId, shotId: firstShot, code: "shot_scene_missing"})
        var combo = findVisual(appWindow.contentItem, "shotScene_" + firstShot)
        tryCompare(combo, "activeFocus", true)
        var point = combo.mapToItem(appWindow.contentItem, 0, 0)
        verify(point.y >= 0 && point.y + combo.height < appWindow.height)
        keyClick(Qt.Key_Space)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Return)
        tryVerify(function() { return projectController.shots[0].sceneId === otherScene })
        runCheck()
        compare(finding("shot_scene_missing", firstShot), undefined)
        compare(projectController.qualityReport.storyboard.episodes[0].scenes[0].shotCount, 1)
        compare(projectController.qualityReport.storyboard.episodes[0].scenes[1].knownSeconds, 3.5)
    }
}
