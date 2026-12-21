import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "CreationAccessibility"
    when: windowShown
    property var appWindow: null
    Component { id: windowComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function init() {
        failOnWarning(/Binding loop|ReferenceError|TypeError|Cannot assign/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/accessible-" + Date.now() + "-" + Math.random()))
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (projectController.hasOpenProject) {
            projectController.markSaved()
            verify(projectController.closeProject())
        }
        appWindow.destroy(); appWindow = null
    }
    function control(name) {
        let result = findChild(appWindow, name)
        if (!result) result = findVisualChild(appWindow.contentItem, name)
        verify(result !== null, name)
        return result
    }
    function findVisualChild(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        for (let child of item.children || []) {
            let found = findVisualChild(child, name)
            if (found) return found
        }
        return null
    }
    function accessible(item, expected) {
        let state = accessibilityTestProbe.accessibleState(item)
        compare(state.name, expected)
        verify(state.focusable)
        return state
    }
    function inView(item) {
        let point = item.mapToItem(appWindow.contentItem, 0, 0)
        return point.x >= -1 && point.x + item.width <= appWindow.width + 1
            && point.y >= -1 && point.y + Math.min(item.height, 30) <= appWindow.height + 1
    }
    function createProject() {
        control("blankEntryButton").clicked()
        control("createProjectButton").clicked()
        tryCompare(projectController, "hasOpenProject", true)
    }
    function makeTask(status) {
        const episodeId = projectController.currentEpisodeId
        const context = projectController.aiContextSnapshot("episode", episodeId, false, false, false)
        const taskId = projectController.prepareAiTask({
            operation: "script_generate", targetType: "episode", targetId: episodeId,
            targetTitle: projectController.currentEpisodeTitle, serviceId: "accessible-fixture",
            serviceName: "本机测试服务", endpoint: "http://127.0.0.1:8080/v1", model: "fixture",
            contextManifestJson: context.contextManifestJson, systemInstruction: "生成候选",
            requestText: "请生成剧本。\n保留此行。"
        })
        verify(taskId.length > 0)
        if (status === "succeeded") {
            verify(projectController.setAiTaskRunning(taskId))
            verify(projectController.completeAiTask(taskId, "候选对白：我们出发吧。", {}))
        }
        return taskId
    }
    function test_ideaAndScriptKeyboardWithoutMutation() {
        let idea = control("initialIdeaField")
        accessible(idea, "最初的故事想法")
        idea.forceActiveFocus(Qt.TabFocusReason)
        idea.text = "还没决定结局。"
        keyClick(Qt.Key_Tab)
        tryCompare(control("projectNameField"), "activeFocus", true)
        tryVerify(() => inView(control("projectNameField")))
        compare(idea.text, "还没决定结局。")
        keyClick(Qt.Key_Backtab)
        tryCompare(idea, "activeFocus", true)
        createProject()
        const questions = appWindow.briefQuestionsView
        verify(questions.count > 0 && questions.count <= 3)
        const question = questions.itemAt(0)
        accessible(question, "跳转到对应创作字段并回答：" + question.text)
        var targetField = null
        for (var fieldIndex = 0; fieldIndex < appWindow.projectStoryFieldsView.count;
             ++fieldIndex) {
            const row = appWindow.projectStoryFieldsView.itemAt(fieldIndex)
            if (row.modelData.key === question.modelData.key) targetField = row.editor
        }
        verify(targetField !== null)
        question.clicked()
        tryCompare(targetField, "activeFocus", true)
        tryVerify(() => inView(targetField))
        let script = control("scriptTextField")
        accessible(script, "本集剧本正文")
        script.forceActiveFocus(Qt.TabFocusReason)
        script.text = "正文不会被 Tab 改写。"
        script.textEdited()
        tryVerify(() => inView(script))
        const before = projectController.scriptText
        keyClick(Qt.Key_Tab)
        verify(!script.activeFocus)
        compare(projectController.scriptText, before)
        tryVerify(() => inView(appWindow.activeFocusItem))
        keyClick(Qt.Key_Backtab)
        tryCompare(script, "activeFocus", true)
        const path = projectController.currentProjectPath
        tryCompare(projectController, "saveStatus", "saved", 4000)
        verify(projectController.closeProject())
        verify(projectController.openProject(path))
        compare(projectController.scriptText, before)
    }
    function test_repeatedControlsAndReadOnlyVersion() {
        createProject()
        verify(projectController.updateDraftField("scriptText", "第一段"))
        const first = projectController.scriptBlocks[0]
        verify(projectController.duplicateScriptBlock(first.id))
        const second = projectController.scriptBlocks[1]
        accessible(control("scriptBlockType_" + first.id), "第1段类型")
        accessible(control("scriptBlockType_" + second.id), "第2段类型")
        let editor = control("scriptBlockEditor_" + second.id)
        accessible(editor, "第2段正文")
        editor.forceActiveFocus(Qt.TabFocusReason)
        tryVerify(() => inView(editor))
        keyClick(Qt.Key_Tab)
        tryVerify(() => inView(appWindow.activeFocusItem))
        control("createScriptVersionButton").clicked()
        tryVerify(() => projectController.scriptVersions.length >= 2)
        const version = projectController.scriptVersions[1]
        verify(projectController.setScriptVersionStatus(version.id, "confirmed"))
        let frozen = control("scriptVersionBlock_" + version.blocks[0].id)
        let state = accessible(frozen, "English版本第1段正文")
        verify(state.readOnly)
        frozen.forceActiveFocus(Qt.TabFocusReason)
        keyClick("x")
        compare(frozen.text, version.blocks[0].text)
    }
    function test_aiPreviewAndCandidateAtMinimumWindow() {
        createProject()
        const taskId = makeTask("awaiting_confirmation")
        const dialog = control("aiGenerationDialog")
        dialog.open(); dialog.showTask(taskId)
        tryCompare(dialog, "opened", true)
        verify(dialog.width <= appWindow.width - 32)
        verify(dialog.height <= appWindow.height - 32)
        accessible(control("aiGenerationOperation"), "AI 创作操作")
        accessible(control("aiGenerationTarget"), "本次创作目标")
        accessible(control("aiGenerationProfile"), "本次文本服务")
        const background = control("aiGenerationAdditionalContext")
        background.forceActiveFocus(Qt.TabFocusReason)
        background.text = "不会因 Tab 添加字符。"
        keyClick(Qt.Key_Tab)
        verify(!background.activeFocus)
        compare(background.text, "不会因 Tab 添加字符。")
        const system = control("aiSystemInstructionPreview")
        verify(accessible(system, "实际发送的系统指令，只读").readOnly)
        const request = control("aiRequestPreview")
        accessible(request, "实际发送的用户消息，可编辑")
        request.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Tab)
        const confirm = control("confirmAiSendButton")
        tryCompare(confirm, "activeFocus", true)
        tryVerify(() => inView(confirm))
        compare(request.text, "请生成剧本。\n保留此行。")
        compare(projectController.aiTask(taskId).status, "awaiting_confirmation")
        // 仅用已保存的候选验证界面，不向任何服务发送内容。
        const candidateId = makeTask("succeeded")
        dialog.showTask(candidateId)
        const editor = control("aiCandidateEditor")
        accessible(editor, "当前候选正文，确认采用前不改正式剧本")
        editor.forceActiveFocus(Qt.TabFocusReason)
        const before = editor.text
        keyClick(Qt.Key_Tab)
        verify(!editor.activeFocus)
        compare(editor.text, before)
        compare(projectController.scriptText, "")
        tryVerify(() => inView(appWindow.activeFocusItem))
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".ai-accessibility.png")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
    function test_workspaceNavigationPreservesDraftAndAdaptsToWidth() {
        createProject()
        const rail = control("workspaceRail")
        tryVerify(() => rail.visible && rail.compact)
        const page = control("projectPageScroll").contentItem
        const script = control("navigate_script")
        verify(waitForRendering(script))
        mouseClick(script)
        tryVerify(() => script.checked && page.contentY > 0)
        const editor = control("scriptTextField")
        tryVerify(() => inView(editor))
        editor.forceActiveFocus(Qt.TabFocusReason)
        editor.text = "车站。黄昏。"
        tryCompare(projectController, "scriptText", editor.text)
        appWindow.width = 1280
        tryCompare(rail, "compact", false)
        const toggle = control("toggleWorkspaceRail")
        toggle.clicked()
        tryCompare(rail, "compact", true)
        toggle.clicked()
        tryCompare(rail, "compact", false)
        const board = control("navigate_storyboard")
        verify(waitForRendering(board))
        mouseClick(board)
        tryCompare(board, "checked", true)
        tryVerify(() => inView(control("createShotButton")))
        control("navigate_sequence").clicked()
        const manager = control("sequenceManagerDialog")
        tryCompare(manager, "opened", true)
        keyClick(Qt.Key_Escape)
        tryCompare(manager, "visible", false)
        const overview = control("navigate_overview")
        verify(waitForRendering(overview))
        mouseClick(overview)
        tryVerify(() => page.contentY <= 1)
        compare(projectController.scriptText, "车站。黄昏。")
        projectController.markSaved()
        verify(projectController.closeProject())
        tryCompare(rail, "visible", false)
        tryVerify(() => inView(control("createProjectButton")))
    }
    function test_aiServiceSettingsFitsAndNamesSensitiveFields() {
        control("openAiServiceSettingsButton").clicked()
        const dialog = control("aiServiceSettingsDialog")
        tryCompare(dialog, "opened", true)
        verify(dialog.width <= appWindow.width - 32)
        verify(dialog.height <= appWindow.height - 32)
        const field = controlIn(dialog, "aiServiceNameField")
        tryVerify(() => field.width > 260 && inView(field))
        const position = field.mapToItem(dialog.contentItem, 0, 0)
        verify(position.x >= 0 && position.x + field.width <= dialog.contentItem.width)
        compare(accessibilityTestProbe.accessibleState(field).name, "服务名称")
        compare(accessibilityTestProbe.accessibleState(controlIn(dialog, "aiServiceCapabilityBox")).name, "服务能力")
        compare(accessibilityTestProbe.accessibleState(controlIn(dialog, "aiServiceEndpointField")).name, "服务地址")
        const password = controlIn(dialog, "aiServiceApiKeyField")
        // Once accessibility is active Qt suppresses the password input's name;
        // before activation it can still return the explicitly supplied label.
        const passwordName = accessibilityTestProbe.accessibleState(password).name
        verify(passwordName === "" || passwordName === "API 密钥")
        compare(accessibilityTestProbe.accessibleState(password).description,
                "密码输入；内容不会回显或由辅助技术读取")
        compare(password.Accessible.labelledBy.text, "API 密钥（可选）")
        compare(accessibilityTestProbe.accessibleState(controlIn(dialog, "aiServiceHandlingNoteField")).name,
                "数据处理说明，将在外部服务任务确认前展示")
        dialog.close()
    }
    function controlIn(parent, name) {
        const direct = findChild(parent, name)
        return direct || findVisualChild(parent.contentItem, name)
    }
}
