import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "WindowsAccessibility"
    when: windowShown
    property var appWindow: null
    Component { id: windowComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function init() {
        failOnWarning(/Binding loop|ReferenceError|TypeError/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/native-accessible-" + Date.now()))
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        tryCompare(nativeAccessibilityProbe, "running", false, 22000)
        if (projectController.hasOpenProject) {
            projectController.markSaved(); verify(projectController.closeProject())
        }
        appWindow.destroy(); appWindow = null
    }
    function readNames(names) {
        verify(nativeAccessibilityProbe.start(names))
        tryCompare(nativeAccessibilityProbe, "running", false, 22000)
        compare(nativeAccessibilityProbe.error, "")
        compare(nativeAccessibilityProbe.results.length, names.length)
        for (let row of nativeAccessibilityProbe.results) {
            verify(row.focusable)
            verify(row.enabled)
        }
        return nativeAccessibilityProbe.results
    }
    function test_creationAndAiThroughWindowsProvider() {
        const idea = findChild(appWindow, "initialIdeaField")
        idea.forceActiveFocus(Qt.TabFocusReason)
        wait(100)
        let rows = readNames(["最初的故事想法", "新作品名称"])
        compare(rows[0].role, "ControlType.Edit")
        verify(rows[0].focused)
        compare(rows[0].readOnly, false)
        findChild(appWindow, "createProjectButton").clicked()
        tryCompare(projectController, "hasOpenProject", true)
        const dialog = findChild(appWindow, "aiGenerationDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        rows = readNames(["AI 创作操作", "本次创作目标", "本次生成要求"])
        compare(rows[0].role, "ControlType.ComboBox")
        compare(rows[2].role, "ControlType.Edit")
        const background = findChild(dialog, "aiGenerationInstruction")
        background.forceActiveFocus(Qt.TabFocusReason)
        background.text = "辅助技术只读查询，尚未发送。"
        keyClick(Qt.Key_Tab)
        compare(background.text, "辅助技术只读查询，尚未发送。")
        rows = readNames(["本次生成要求"])
        compare(rows[0].readOnly, false)
        compare(rows[0].value, background.text)
        compare(projectController.aiGenerationTasks.length, 0)
        const episodeId = projectController.currentEpisodeId
        const context = projectController.aiContextSnapshot("episode", episodeId, false, false, false)
        const taskId = projectController.prepareAiTask({
            operation: "script_generate", targetType: "episode", targetId: episodeId,
            targetTitle: projectController.currentEpisodeTitle, serviceId: "native-accessible-fixture",
            serviceName: "本机测试服务", endpoint: "http://127.0.0.1:8080/v1", model: "fixture",
            contextManifestJson: context.contextManifestJson, systemInstruction: "系统指令只读",
            requestText: "发送预览尚未确认。"
        })
        verify(taskId.length > 0)
        dialog.showTask(taskId)
        const request = findChild(dialog, "aiRequestPreview")
        request.forceActiveFocus(Qt.TabFocusReason)
        wait(100)
        rows = readNames(["实际发送的系统指令，只读", "实际发送的用户消息，可编辑"])
        compare(rows[0].readOnly, true)
        compare(rows[1].readOnly, false)
        verify(rows[1].focused)
        compare(rows[1].value, "发送预览尚未确认。")
        compare(projectController.aiTask(taskId).status, "awaiting_confirmation")
        dialog.close()
    }
    function test_aiServiceSettingsNamesAndPasswordProtection() {
        const open = findChild(appWindow, "openAiServiceSettingsButton")
        appWindow.requestActivate()
        tryVerify(function() { return appWindow.active }, 3000)
        open.clicked()
        const dialog = findChild(appWindow, "aiServiceSettingsDialog")
        tryCompare(dialog, "opened", true)
        verify(dialog.width <= appWindow.width - 32)
        verify(dialog.height <= appWindow.height - 32)
        const name = findChild(dialog, "aiServiceNameField")
        name.forceActiveFocus(Qt.TabFocusReason)
        wait(100)
        let rows = readNames([
            { name: "服务名称", role: "ControlType.Edit" },
            { name: "服务能力", role: "ControlType.ComboBox" },
            { name: "兼容协议，只读", role: "ControlType.Edit" },
            { name: "服务地址", role: "ControlType.Edit" },
            { name: "模型标识", role: "ControlType.Edit" }
        ])
        compare(rows[0].role, "ControlType.Edit")
        compare(rows[1].role, "ControlType.ComboBox")
        compare(rows[2].readOnly, true)
        const password = findChild(dialog, "aiServiceApiKeyField")
        password.forceActiveFocus(Qt.TabFocusReason)
        wait(80)
        rows = readNames([{ name: "", role: "ControlType.Edit", password: true }])
        compare(rows[0].role, "ControlType.Edit")
        verify(rows[0].password)
        compare(rows[0].labelledBy, "API 密钥（可选）")
        verify(!("value" in rows[0]))
        const handling = findChild(dialog, "aiServiceHandlingNoteField")
        handling.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(handling, "activeFocus", true, 1500)
        wait(80)
        rows = readNames(["数据处理说明，将在外部服务任务确认前展示"])
        verify(rows[0].focused)
        handling.text = "外部服务处理范围测试；不触发网络请求。"
        keyClick(Qt.Key_Tab)
        compare(handling.text, "外部服务处理范围测试；不触发网络请求。")
        compare(projectController.aiGenerationTasks.length, 0)
        compare(aiSettingsController.errorMessage, "")
        dialog.close()
    }
}
