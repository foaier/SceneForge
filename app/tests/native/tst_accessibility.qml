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
    function findVisualChild(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        for (const child of item.children || []) {
            const found = findVisualChild(child, name)
            if (found) return found
        }
        return null
    }
    function test_creationAndAiThroughWindowsProvider() {
        const idea = findChild(appWindow, "initialIdeaField")
        idea.forceActiveFocus(Qt.TabFocusReason)
        wait(100)
        let rows = readNames([
            { name: "最初的故事想法", role: "ControlType.Edit", waitForFocus: true },
            "新作品名称"
        ])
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
        rows = readNames([
            "实际发送的系统指令，只读",
            { name: "实际发送的用户消息，可编辑", role: "ControlType.Edit", waitForFocus: true }
        ])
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
            { name: "服务协议状态，只读", role: "ControlType.Edit" },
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
        rows = readNames([{
            name: "数据处理说明，将在外部服务任务确认前展示",
            role: "ControlType.Edit", waitForFocus: true
        }])
        verify(rows[0].focused,
               "Windows UI Automation did not report focus for image selection state: "
                   + JSON.stringify(rows[0]))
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
        tryCompare(description, "activeFocus", true)
        wait(100)
        let rows = readNames([
            { name: "画面描述", role: "ControlType.Edit", waitForFocus: true },
            { name: "预计时长，单位秒", role: "ControlType.Edit" }
        ])
        verify(rows[0].focused,
               "Windows UI Automation did not report focus for shot description: "
                   + JSON.stringify(rows[0]))
        compare(rows[0].readOnly, false)
        compare(rows[1].readOnly, false)
        shotDialog.close()

        const assetsDialog = findChild(appWindow, "visualAssetsDialog")
        assetsDialog.showReference(referenceId)
        tryCompare(assetsDialog, "opened", true)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
        assetsDialog.acceptImage(visualImageFixture)
        verify(assetsDialog.selectedId.length > 0)
        const rightsNote = findChild(assetsDialog, "visualAssetRightsNote")
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
        rightsNote.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(rightsNote, "activeFocus", true)
        wait(100)
        rows = readNames([
            { name: "图片来源或作者", role: "ControlType.Edit" },
            { name: "图片授权状态", role: "ControlType.ComboBox" },
            { name: "授权依据与使用范围", role: "ControlType.Edit", waitForFocus: true },
            { name: "图片选择状态", role: "ControlType.ComboBox" }
        ])
        compare(rows[0].readOnly, false)
        compare(rows[1].role, "ControlType.ComboBox")
        verify(rows[2].focused,
               "Windows UI Automation did not report focus for image rights note: "
                   + JSON.stringify(rows[2]))
        compare(rows[2].readOnly, false)
        compare(rows[3].role, "ControlType.ComboBox")
        keyClick(Qt.Key_Tab)
        const status = findChild(assetsDialog, "visualAssetStatus")
        tryCompare(status, "activeFocus", true)
        wait(100)
        rows = readNames([{
            name: "图片选择状态", role: "ControlType.ComboBox", waitForFocus: true
        }])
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
        tryCompare(prompt, "activeFocus", true)
        wait(100)
        rows = readNames([
            { name: "图片生成服务", role: "ControlType.ComboBox" },
            { name: "图片生成要求", role: "ControlType.Edit", waitForFocus: true },
            { name: "发送视觉参考说明与用途", role: "ControlType.CheckBox" },
            { name: "发送关联场次信息", role: "ControlType.CheckBox" },
            { name: "发送关联镜头设计", role: "ControlType.CheckBox" },
            { name: "发送关联镜头或场次的剧本段落", role: "ControlType.CheckBox" },
            { name: "发送关联创作设定", role: "ControlType.CheckBox" },
            { name: "选作图像参考：visual-fixture.png（候选）", role: "ControlType.CheckBox" },
            { name: "图片画幅", role: "ControlType.ComboBox" },
            { name: "候选图片数量", role: "ControlType.ComboBox" }
        ])
        verify(rows[1].focused,
               "Windows UI Automation did not report focus for image generation prompt: "
                   + JSON.stringify(rows[1]))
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
        tryCompare(imageInput, "activeFocus", true)
        keyClick(Qt.Key_Space)
        tryVerify(function() { return imageInput.checked })
        rows = readNames([
            { name: "选作图像参考：visual-fixture.png（候选）", role: "ControlType.CheckBox" },
            { name: "候选图片数量", role: "ControlType.ComboBox",
              enabled: false, focusable: false }
        ])
        compare(rows[0].checked, true)
        compare(rows[1].enabled, false)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
        imageInput.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(imageInput, "activeFocus", true)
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
        tryCompare(imageInput, "activeFocus", true)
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

    function test_videoCandidatePartialReferenceControlsThroughWindowsProvider() {
        verify(projectController.createProject("视频候选辅助技术验收", ""))
        verify(projectController.createScene())
        const sceneId = projectController.scenes[0].id
        verify(projectController.createShot(sceneId))
        const shot = projectController.shots[0]
        const reviewDialog = findChild(appWindow, "videoCandidateReviewDialog")
        reviewDialog.showShot(shot)
        tryCompare(reviewDialog, "opened", true)
        reviewDialog.candidates = [{
            id: "accessibility-candidate", taskId: "accessibility-task",
            format: "mp4", durationMilliseconds: 5000, audioStatus: "unknown",
            reviewStatus: "pending_review", generatedAt: "2026-12-04T00:00:00Z",
            targetTitle: shot.title, serviceName: "本机界面样例", model: "未调用",
            requestText: "只用于控件名称检查", contextSourceSummary: "",
            referenceSummary: "", networkScope: "local",
            authorizationState: "not_required", rightsStatus: "unknown", metadata: {}
        }]
        const candidateList = findChild(reviewDialog, "videoCandidateList")
        tryVerify(function() { return candidateList.itemAtIndex(0) !== null })
        const partialButton = findVisualChild(candidateList.itemAtIndex(0),
            "partialReferenceVideoCandidate_accessibility-candidate")
        verify(partialButton)
        partialButton.clicked()
        const partialDialog = findChild(reviewDialog, "partialVideoReferenceDialog")
        tryCompare(partialDialog, "opened", true)
        const aspects = findChild(partialDialog, "partialReferenceAspectRepeater")
        tryVerify(function() { return aspects.itemAt(0) !== null })
        const character = findVisualChild(aspects.itemAt(0), "partialReferenceAspect_character")
        verify(character)
        character.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(character, "activeFocus", true)
        wait(100)
        const rows = readNames([
            { name: "局部参考要素：角色", role: "ControlType.CheckBox", waitForFocus: true },
            { name: "局部参考补充说明", role: "ControlType.Edit" },
            { name: "保存为局部参考", role: "ControlType.Button",
              enabled: false, focusable: false }
        ])
        compare(rows[0].checkable, true)
        verify(rows[0].focused)
        compare(rows[1].role, "ControlType.Edit")
        compare(rows[1].readOnly, false)
        compare(rows[2].enabled, false)
        partialDialog.close()
        reviewDialog.close()
        compare(projectController.aiGenerationTasks.length, 0)
    }

    function test_characterReferenceFieldsThroughWindowsProvider() {
        verify(projectController.createProject("角色外观字段辅助技术验收", ""))
        tryCompare(projectController, "hasOpenProject", true)
        verify(projectController.createBibleItem("character", "辅助技术角色",
                                                  "仅用于 UI Automation 检查。"))
        const repeater = findChild(appWindow, "bibleItemRepeater")
        verify(repeater)
        tryVerify(function() { return repeater.itemAt(0) !== null })

        const fields = [
            { key: "costume", label: "常用服装" },
            { key: "hairstyle", label: "发型" },
            { key: "ageAppearance", label: "年龄感" },
            { key: "bodyType", label: "体态" },
            { key: "signatureFeatures", label: "标志特征" }
        ]
        const controls = fields.map(field => {
            const control = findChild(repeater.itemAt(0), "bibleDetail_" + field.key)
            verify(control, "缺少角色外观字段控件：" + field.key)
            return control
        })

        controls[0].forceActiveFocus(Qt.TabFocusReason)
        tryCompare(controls[0], "activeFocus", true)
        wait(100)
        const rows = readNames(fields.map(field => ({
            name: "辅助技术角色 · " + field.label,
            role: "ControlType.Edit"
        })))
        for (let index = 0; index < fields.length; ++index) {
            compare(rows[index].readOnly, false, fields[index].key)
        }

        controls[0].text = "深蓝色长风衣"
        keyClick(Qt.Key_Return)
        tryVerify(function() {
            return projectController.bibleItems[0].details.costume === "深蓝色长风衣"
        })
        compare(projectController.aiGenerationTasks.length, 0)
    }

    function test_videoGenerationControlsThroughWindowsProvider() {
        verify(projectController.createProject("视频生成控件辅助技术验收", ""))
        verify(projectController.createScene())
        const sceneId = projectController.scenes[0].id
        verify(projectController.createShot(sceneId))
        const shot = projectController.shots[0]
        const generationDialog = findChild(appWindow, "videoGenerationDialog")
        generationDialog.showShot(shot)
        tryCompare(generationDialog, "opened", true)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)

        const cameraAngle = findChild(generationDialog, "videoCameraAngle")
        verify(cameraAngle)
        cameraAngle.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(cameraAngle, "activeFocus", true)
        const continuityIntent = findChild(generationDialog, "videoContinuityIntent")
        verify(continuityIntent)
        continuityIntent.currentIndex = 1
        verify(findChild(generationDialog, "videoContinuityChangeNote").visible)
        wait(100)
        const rows = readNames([
            { name: "视频生成要求", role: "ControlType.Edit" },
            { name: "主体", role: "ControlType.Edit" },
            { name: "动作", role: "ControlType.Edit" },
            { name: "表情姿态", role: "ControlType.Edit" },
            { name: "场景环境", role: "ControlType.Edit" },
            { name: "景别构图", role: "ControlType.Edit" },
            { name: "机位", role: "ControlType.Edit" },
            { name: "镜头运动", role: "ControlType.Edit" },
            { name: "情绪", role: "ControlType.Edit" },
            { name: "节奏", role: "ControlType.Edit" },
            { name: "视觉风格", role: "ControlType.Edit" },
            { name: "保留元素", role: "ControlType.Edit" },
            { name: "避免元素", role: "ControlType.Edit" },
            { name: "优先参考", role: "ControlType.Edit" },
            { name: "运动元素", role: "ControlType.Edit" },
            { name: "静止元素", role: "ControlType.Edit" },
            { name: "连续性意图", role: "ControlType.ComboBox" },
            { name: "有意变化说明", role: "ControlType.Edit" }
        ])
        compare(rows[6].readOnly, false)
        verify(rows[6].focusable)
        compare(findChild(generationDialog, "prepareVideoGeneration").enabled, false)
        generationDialog.close()
        compare(projectController.aiGenerationTasks.length, 0)
    }

    function test_videoContextSelectionThroughWindowsProvider() {
        verify(projectController.createProject("视频上下文选择辅助技术验收", ""))
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.createBibleItem("character", "林岚", "穿深色外套"))
        const bibleId = projectController.bibleItems[0].id
        verify(projectController.setShotBibleReference(projectController.shots[0].id, bibleId, true))
        const generationDialog = findChild(appWindow, "videoGenerationDialog")
        generationDialog.showShot(projectController.shots[0])
        tryCompare(generationDialog, "opened", true)
        findChild(generationDialog, "videoIncludeBible").checked = true
        const repeater = findChild(generationDialog, "videoContextSourceRepeater")
        const sourceIndex = generationDialog.contextSourceOptions().findIndex(
            source => source.id === bibleId)
        verify(sourceIndex >= 0)
        tryVerify(function() { return repeater.itemAt(sourceIndex) !== null })
        const choice = repeater.itemAt(sourceIndex)
        choice.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(choice, "activeFocus", true)
        const rows = readNames([{ name: choice.text, role: "ControlType.CheckBox" }])
        compare(rows[0].checkable, true)
        keyClick(Qt.Key_Space)
        compare(choice.checked, false)
        compare(generationDialog.inputValues().contextOptions.excludedSourceIds, [bibleId])
        generationDialog.close()
        compare(projectController.aiGenerationTasks.length, 0)
    }

    function test_videoCandidateContinuityReviewThroughWindowsProvider() {
        verify(projectController.createProject("视频连续性复核辅助技术验收", ""))
        verify(projectController.createScene())
        const sceneId = projectController.scenes[0].id
        verify(projectController.createShot(sceneId))
        const shot = projectController.shots[0]
        const reviewDialog = findChild(appWindow, "videoCandidateReviewDialog")
        reviewDialog.showShot(shot)
        tryCompare(reviewDialog, "opened", true)
        reviewDialog.candidates = [{
            id: "continuity-accessibility-candidate", taskId: "continuity-accessibility-task",
            format: "mp4", durationMilliseconds: 5000, audioStatus: "unknown",
            reviewStatus: "pending_review", generatedAt: "2026-12-04T00:00:00Z",
            targetTitle: shot.title, serviceName: "本机界面样例", model: "未调用",
            requestText: "只用于控件名称检查", contextSourceSummary: "", referenceSummary: "",
            networkScope: "local", authorizationState: "not_required", rightsStatus: "unknown",
            metadata: {}
        }]
        const list = findChild(reviewDialog, "videoCandidateList")
        tryVerify(function() { return list.itemAtIndex(0) !== null })
        const markIntentional = findVisualChild(list.itemAtIndex(0),
            "intentionalContinuityVideoCandidate_continuity-accessibility-candidate")
        verify(markIntentional)
        markIntentional.clicked()
        const continuityDialog = findChild(reviewDialog,
            "videoCandidateContinuityReviewDialog")
        tryCompare(continuityDialog, "opened", true)
        const reason = findChild(continuityDialog, "videoCandidateContinuityReason")
        const save = findChild(continuityDialog, "saveVideoCandidateContinuityReview")
        verify(reason)
        verify(save)
        compare(save.enabled, false)
        reason.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(reason, "activeFocus", true)
        keyClick(Qt.Key_X)
        wait(100)
        const rows = readNames([
            { name: "有意变化原因", role: "ControlType.Edit", waitForFocus: true },
            { name: "保存有意变化", role: "ControlType.Button", enabled: true }
        ])
        compare(rows[0].value, "x")
        verify(rows[0].focused)
        compare(save.enabled, true)
        continuityDialog.close()
        reviewDialog.close()
        compare(projectController.aiGenerationTasks.length, 0)
    }
}
