import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "WindowsAccessibility"
    when: windowShown
    property var appWindow: null
    property string temporaryImageProfileId: ""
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
        if (temporaryImageProfileId.length > 0) {
            verify(aiSettingsController.removeProfile(temporaryImageProfileId),
                   aiSettingsController.errorMessage)
            temporaryImageProfileId = ""
        }
    }
    function readNames(names) {
        verify(nativeAccessibilityProbe.start(names))
        tryCompare(nativeAccessibilityProbe, "running", false, 22000)
        compare(nativeAccessibilityProbe.error, "")
        compare(nativeAccessibilityProbe.results.length, names.length)
        for (let index = 0; index < nativeAccessibilityProbe.results.length; ++index) {
            const row = nativeAccessibilityProbe.results[index]
            const requested = names[index]
            const expectedEnabled = typeof requested === "object"
                && requested.enabled !== undefined ? requested.enabled : true
            const expectedFocusable = typeof requested === "object"
                && requested.focusable !== undefined ? requested.focusable : true
            compare(row.focusable, expectedFocusable)
            compare(row.enabled, expectedEnabled)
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
    function test_storyboardAndVisualReferenceControlsThroughWindowsProvider() {
        verify(projectController.createProject("分镜辅助技术验收", ""))
        verify(projectController.createScene())
        const sceneId = projectController.scenes[0].id
        verify(projectController.createShot(sceneId))
        const shotId = projectController.shots[0].id
        verify(projectController.createVisualReference(sceneId))
        const referenceId = projectController.visualReferences[0].id
        verify(projectController.setVisualReferenceShot(referenceId, shotId, true))
        verify(projectController.createBibleItem("character", "辅助技术角色", "仅用于控件可达性验证。"))
        const bibleItem = projectController.bibleItems[projectController.bibleItems.length - 1]
        verify(projectController.setVisualReferenceBibleItem(referenceId, bibleItem.id, true))

        const shotDialog = findChild(appWindow, "shotDesignDialog")
        shotDialog.showShot(projectController.shots[0])
        tryCompare(shotDialog, "opened", true)
        const description = findChild(shotDialog, "shotDesignDescription")
        description.forceActiveFocus(Qt.TabFocusReason)
        wait(100)
        let rows = readNames([
            { name: "画面描述", role: "ControlType.Edit" },
            { name: "预计时长，单位秒", role: "ControlType.Edit" }
        ])
        verify(rows[0].focused)
        compare(rows[0].readOnly, false)
        compare(rows[1].readOnly, false)
        shotDialog.close()

        const assetsDialog = findChild(appWindow, "visualAssetsDialog")
        assetsDialog.showReference(referenceId)
        tryCompare(assetsDialog, "opened", true)
        assetsDialog.acceptImage(visualImageFixture)
        verify(assetsDialog.selectedId.length > 0)
        const rightsNote = findChild(assetsDialog, "visualAssetRightsNote")
        rightsNote.forceActiveFocus(Qt.TabFocusReason)
        wait(100)
        rows = readNames([
            { name: "图片来源或作者", role: "ControlType.Edit" },
            { name: "图片授权状态", role: "ControlType.ComboBox" },
            { name: "授权依据与使用范围", role: "ControlType.Edit" },
            { name: "图片选择状态", role: "ControlType.ComboBox" }
        ])
        compare(rows[0].readOnly, false)
        compare(rows[1].role, "ControlType.ComboBox")
        verify(rows[2].focused)
        compare(rows[2].readOnly, false)
        compare(rows[3].role, "ControlType.ComboBox")
        keyClick(Qt.Key_Tab)
        const status = findChild(assetsDialog, "visualAssetStatus")
        tryCompare(status, "activeFocus", true)
        wait(100)
        rows = readNames([{ name: "图片选择状态", role: "ControlType.ComboBox" }])
        verify(rows[0].focused)

        const generator = findChild(assetsDialog, "imageGenerationDialog")
        temporaryImageProfileId = aiSettingsController.upsertProfile({
            name: "RFC-003 本机审核预览测试服务",
            capability: "image",
            protocol: "openai_compatible",
            endpoint: "http://127.0.0.1:9/v1",
            model: "accessibility-preview-test",
            dataHandlingNote: "测试用回环地址；仅生成预览，不发送请求。"
        })
        verify(temporaryImageProfileId.length > 0, aiSettingsController.errorMessage)
        verify(aiSettingsController.saveCredential(temporaryImageProfileId,
                                                    "process-memory-test-credential"),
               aiSettingsController.errorMessage)
        verify(aiSettingsController.setDefaultService("image", temporaryImageProfileId),
               aiSettingsController.errorMessage)
        generator.openForReference(referenceId)
        tryCompare(generator, "opened", true)
        const prompt = findChild(generator, "imageGenerationPrompt")
        prompt.text = "画面显示雨夜车站的暖色灯光。"
        prompt.forceActiveFocus(Qt.TabFocusReason)
        wait(100)
        rows = readNames([
            { name: "图片生成服务", role: "ControlType.ComboBox" },
            { name: "图片生成要求", role: "ControlType.Edit" },
            { name: "发送视觉参考说明与用途", role: "ControlType.CheckBox" },
            { name: "发送关联场次信息", role: "ControlType.CheckBox" },
            { name: "发送关联镜头设计", role: "ControlType.CheckBox" },
            { name: "发送关联镜头或场次的剧本段落", role: "ControlType.CheckBox" },
            { name: "发送关联创作设定", role: "ControlType.CheckBox" },
            { name: "选作图像参考：visual-fixture.png（候选）", role: "ControlType.CheckBox" },
            { name: "图片画幅", role: "ControlType.ComboBox" },
            { name: "候选图片数量", role: "ControlType.ComboBox" }
        ])
        verify(rows[1].focused)
        compare(rows[1].readOnly, false)
        compare(rows[2].checkable, true)
        compare(rows[2].checked, true)
        compare(rows[3].checkable, true)
        compare(rows[3].checked, true)
        compare(rows[4].checkable, true)
        compare(rows[4].checked, false)
        compare(rows[5].checkable, true)
        compare(rows[5].checked, false)
        compare(rows[6].checkable, true)
        compare(rows[6].checked, false)
        compare(rows[7].checkable, true)
        compare(rows[7].checked, false)
        compare(rows[9].enabled, true)

        const imageInputs = findChild(generator, "imageGenerationReferenceAssets")
        verify(imageInputs)
        compare(imageInputs.count, 1)
        const imageInput = imageInputs.itemAt(0)
        verify(imageInput)
        compare(imageInput.objectName,
                "imageGenerationReferenceAsset_" + assetsDialog.selectedId)
        imageInput.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        tryVerify(function() { return imageInput.checked })
        rows = readNames([
            { name: "选作图像参考：visual-fixture.png（候选）", role: "ControlType.CheckBox" },
            { name: "候选图片数量", role: "ControlType.ComboBox",
              enabled: false, focusable: false }
        ])
        compare(rows[0].checked, true)
        compare(rows[1].enabled, false)
        keyClick(Qt.Key_Space)
        tryVerify(function() { return !imageInput.checked })
        rows = readNames([
            { name: "选作图像参考：visual-fixture.png（候选）", role: "ControlType.CheckBox" },
            { name: "候选图片数量", role: "ControlType.ComboBox" }
        ])
        compare(rows[0].checked, false)
        compare(rows[1].enabled, true)
        compare(projectController.aiGenerationTasks.length, 0)

        imageInput.forceActiveFocus(Qt.TabFocusReason)
        keyClick(Qt.Key_Space)
        tryVerify(function() { return imageInput.checked })
        const preview = findChild(generator, "previewImageGenerationRequest")
        tryVerify(function() { return preview.enabled })
        preview.clicked()
        tryCompare(generator, "reviewMode", true)
        verify(generator.taskId.length > 0)
        const previewTaskId = generator.taskId
        const task = projectController.aiTask(previewTaskId)
        compare(task.status, "awaiting_confirmation")
        compare(aiImageGenerationController.busy, false)
        const manifest = JSON.parse(task.contextManifestJson)
        compare(manifest.candidateCount, 1)
        compare(manifest.referenceAssetIds.length, 1)
        compare(manifest.contextOptions.includeBible, false, task.contextManifestJson)
        verify(task.requestText.indexOf("辅助技术角色") < 0, task.requestText)

        rows = readNames([
            { name: "发送给图片服务的生成指令", role: "ControlType.Edit" },
            { name: "发送给图片服务的完整请求内容", role: "ControlType.Edit" }
        ])
        compare(rows[0].readOnly, true)
        compare(rows[1].readOnly, true)
        verify(rows[0].value.indexOf("分镜设计的图片") >= 0)
        verify(rows[1].value.indexOf("雨夜车站的暖色灯光") >= 0)
        verify(rows[1].value.indexOf("辅助技术角色") < 0, rows[1].value)

        generator.abandonPreview()
        compare(projectController.aiTask(previewTaskId).status, "cancelled")
        compare(aiImageGenerationController.busy, false)
        generator.close()
        assetsDialog.close()
    }
}
