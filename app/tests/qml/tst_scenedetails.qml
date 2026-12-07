import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SceneDetailsWorkflow"
    when: windowShown
    property var appWindow: null
    property string sceneId: ""
    property string blockId: ""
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
    function control(dialog, name) {
        return findChild(dialog, name) || findVisual(dialog.contentItem, name)
    }
    function setText(item, value) {
        // 使用文本编辑操作保留绑定，直接赋值会改变 QML 绑定本身。
        item.remove(0, item.length)
        item.insert(0, value)
    }
    function init() {
        failOnWarning(/file:.*SceneDetailsDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/scene-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("场次信息验证", ""))
        verify(projectController.createScene())
        sceneId = projectController.scenes[0].id
        blockId = projectController.scriptBlocks[0].id
        verify(projectController.setScriptBlockScene(blockId, sceneId))
        verify(projectController.updateScriptBlock(blockId, "action", "林岚拾起旧怀表。"))
        verify(projectController.createScene())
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
    function tabTo(item, backwards) {
        verify(item !== null)
        for (var i = 0; i < 40 && !item.activeFocus; ++i)
            keyClick(backwards ? Qt.Key_Backtab : Qt.Key_Tab, backwards ? Qt.ShiftModifier : Qt.NoModifier)
        verify(item.activeFocus, "键盘未能到达 " + item.objectName)
    }
    function openDialog() {
        var button = findVisual(appWindow.contentItem, "editSceneDetails_" + sceneId)
        verify(button !== null)
        var viewport = findChild(appWindow, "projectPageScroll").contentItem
        var point = button.mapToItem(viewport.contentItem, 0, 0)
        viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, point.y - 20))
        button.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(button, "activeFocus", true)
        keyClick(Qt.Key_Space)
        var dialog = findChild(appWindow, "sceneDetailsDialog")
        tryCompare(dialog, "opened", true)
        tryCompare(control(dialog, "sceneDetailsSetting"), "activeFocus", true)
        return dialog
    }
    function breakdown() { return projectController.sceneDetailsSnapshot(sceneId).scene.breakdown }
    function test_sceneVisualToneExceptionPersistsAndCanBeCleared() {
        var dialog = openDialog()
        var field = control(dialog, "sceneDetails_visualToneException")
        verify(field !== null, "缺少场次级视觉基调例外输入")
        var note = "本场是回忆片段，改用黑白二维线稿，保留角色服装。"
        setText(field, note)
        dialog.apply()
        tryCompare(dialog, "visible", false)
        compare(breakdown().visualToneException, note)
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        dialog = openDialog()
        field = control(dialog, "sceneDetails_visualToneException")
        compare(field.text, note)
        setText(field, "")
        dialog.apply()
        tryCompare(dialog, "visible", false)
        verify(!breakdown().visualToneException)
    }

    function test_keyboardApplyAndReopen() {
        var dialog = openDialog()
        var before = JSON.stringify(projectController.scenes)
        keyClick(Qt.Key_Space)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Return)
        compare(control(dialog, "sceneDetailsSetting").currentIndex, 1)
        var location = control(dialog, "sceneDetails_location")
        tabTo(location)
        keyClick(Qt.Key_L)
        var action = control(dialog, "sceneDetails_actionSummary")
        tabTo(action)
        var viewport = control(dialog, "sceneDetailsForm").contentItem
        tryVerify(function() {
            var position = action.mapToItem(viewport, 0, 0)
            return position.y >= 0 && position.y + action.height <= viewport.height
        }, 2000, "获得键盘焦点的字段必须完整滚动到可视区域")
        keyClick(Qt.Key_A)
        keyClick(Qt.Key_Return)
        keyClick(Qt.Key_B)
        compare(JSON.stringify(projectController.scenes), before)
        keyClick(Qt.Key_Tab)
        tryCompare(control(dialog, "sceneDetails_emotionalGoal"), "activeFocus", true)
        compare(action.text.toLowerCase(), "a\nb")
        keyClick(Qt.Key_Backtab, Qt.ShiftModifier)
        tryCompare(action, "activeFocus", true)
        verify(control(dialog, "sceneDetailsForm").contentItem.contentY > 0)
        tabTo(control(dialog, "applySceneDetails"))
        keyClick(Qt.Key_Space)
        tryCompare(dialog, "visible", false)
        compare(breakdown().location.toLowerCase(), "l")
        compare(breakdown().actionSummary.toLowerCase(), "a\nb")
        compare(breakdown().setting, "interior")
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        dialog = openDialog()
        compare(control(dialog, "sceneDetails_actionSummary").text.toLowerCase(), "a\nb")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
    function test_cancelContextAndChineseFields() {
        var dialog = openDialog()
        setText(control(dialog, "sceneDetails_location"), "旧钟楼 <二层>")
        setText(control(dialog, "sceneDetails_timeOfDay"), "第二天清晨，雨后")
        setText(control(dialog, "sceneDetails_characters"), "林岚\n钟表匠")
        setText(control(dialog, "sceneDetails_props"), "怀表与信封")
        setText(control(dialog, "sceneDetails_emotionalGoal"), "从不安转为释然")
        tabTo(control(dialog, "sceneDetailsScriptTab"))
        keyClick(Qt.Key_Space)
        var script = control(dialog, "sceneDetailsScript")
        verify(script.visible && script.readOnly)
        compare(script.text, "1. 林岚拾起旧怀表。")
        script.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_X)
        compare(script.text, "1. 林岚拾起旧怀表。")
        var editTab = control(dialog, "sceneDetailsEditTab")
        editTab.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        compare(control(dialog, "sceneDetails_characters").text, "林岚\n钟表匠")
        var location = control(dialog, "sceneDetails_location")
        location.forceActiveFocus(Qt.TabFocusReason)
        control(dialog, "sceneDetailsForm").contentItem.contentY = 0
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".scene-details.png")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(breakdown().location, "")
        dialog = openDialog()
        compare(control(dialog, "sceneDetails_location").text, "")
        setText(control(dialog, "sceneDetails_location"), "保存中文地点")
        dialog.apply()
        tryCompare(dialog, "visible", false)
        compare(breakdown().location, "保存中文地点")
    }
    function test_staleScriptAndDeletedScene() {
        var dialog = openDialog()
        setText(control(dialog, "sceneDetails_location"), "旧窗口中的编辑")
        verify(projectController.updateScriptBlock(blockId, "action", "剧本已更新"))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(control(dialog, "sceneDetails_location").text, "旧窗口中的编辑")
        compare(breakdown().location, "")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        verify(projectController.removeScene(sceneId))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
    function test_changeShowsReviewEvidence() {
        verify(projectController.createShot(sceneId))
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var dialog = openDialog()
        setText(control(dialog, "sceneDetails_location"), "钟楼 <二层>")
        dialog.apply()
        tryCompare(dialog, "visible", false)
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var impact = projectController.storyImpacts.find(item => item.sourceItemId === sceneId)
        verify(impact !== undefined)
        compare(impact.reviewStatus, "open")
        var label = findVisual(appWindow.contentItem, "storyImpactEvidence_" + impact.id)
        verify(label !== null)
        compare(label.textFormat, Text.PlainText)
        verify(label.text.indexOf("地点：待决定 → 钟楼 <二层>") >= 0)
        compare(projectController.shots[0].description, "")
    }
    function test_projectSwitchCannotApply() {
        var dialog = openDialog()
        setText(control(dialog, "sceneDetails_location"), "旧作品地点")
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject() && projectController.createProject("另一作品", ""))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(projectController.scenes.length, 0)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
}
