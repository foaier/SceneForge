import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "VideoGenerationWorkflow"
    when: windowShown
    property var appWindow: null
    property var reviewDialog: null
    property string shotId: ""
    property string contextTestProfileId: ""

    Component {
        id: windowComponent
        ApplicationWindow {
            visible: true
            width: 920
            height: 720
            SceneForgeApp.VideoGenerationDialog {
                projects: projectController
                generationController: aiVideoGenerationController
                settingsController: aiSettingsController
            }
        }
    }

    Component {
        id: reviewComponent
        SceneForgeApp.VideoCandidateReviewDialog {
            projects: projectController
        }
    }

    function init() {
        failOnWarning(/file:.*Video(GenerationDialog|ContextSources).qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory
            + "/video-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("视频生成界面", ""))
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        shotId = projectController.shots[0].id
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }

    function cleanup() {
        if (contextTestProfileId) {
            verify(aiSettingsController.removeProfile(contextTestProfileId))
            contextTestProfileId = ""
        }
        if (reviewDialog) {
            reviewDialog.destroy()
            reviewDialog = null
        }
        appWindow.destroy()
        appWindow = null
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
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

    function test_inputsAndNoUnverifiedSubmission() {
        const dialog = findChild(appWindow, "videoGenerationDialog")
        const shot = projectController.shots[0]
        dialog.showShot(shot)
        tryCompare(dialog, "opened", true)
        verify(findChild(dialog, "videoGenerationPrompt"))
        verify(findChild(dialog, "videoVisualType"))
        verify(findChild(dialog, "videoIncludeScene"))
        const continuityIntent = findChild(dialog, "videoContinuityIntent")
        verify(continuityIntent)
        compare(dialog.inputValues().continuityIntent, "maintain")
        continuityIntent.currentIndex = 1
        const continuityNote = findChild(dialog, "videoContinuityChangeNote")
        verify(continuityNote.visible)
        continuityNote.text = "主角本场换上深色外套。"
        compare(dialog.inputValues().continuityIntent, "intentional_change")
        compare(dialog.inputValues().continuityChangeNote, "主角本场换上深色外套。")
        const cameraAngle = findChild(dialog, "videoCameraAngle")
        verify(cameraAngle)
        cameraAngle.text = "低机位仰拍"
        compare(dialog.inputValues().cameraAngle, "低机位仰拍")
        const preferredReferences = findChild(dialog, "videoPreferredReferenceElements")
        verify(preferredReferences)
        preferredReferences.text = "林岚的外观、深色外套与站台冷色灯光"
        compare(dialog.inputValues().preferredReferenceElements,
                "林岚的外观、深色外套与站台冷色灯光")
        verify(findChild(dialog, "videoMotionElements"))
        const submit = findChild(dialog, "confirmVideoGeneration")
        compare(submit.visible, false)
        compare(findChild(dialog, "prepareVideoGeneration").enabled, false)
        dialog.close()
    }

    function test_batchRequiresStoryboardConfirmationAndShowsOverrides() {
        const dialog = findChild(appWindow, "videoGenerationDialog")
        const scene = projectController.scenes[0]
        verify(projectController.createShot(scene.id))
        dialog.showScene(scene)
        tryCompare(dialog, "opened", true)
        compare(dialog.batchMode, true)
        compare(dialog.batchShots.length, 2)
        verify(findChild(dialog, "videoBatchStoryboardConfirmed"))
        verify(findChild(dialog, "videoBatchOverrides"))
        const overrideRepeater = findChild(dialog, "videoBatchOverrideRepeater")
        verify(overrideRepeater)
        tryVerify(function() {
            return overrideRepeater.itemAt(0) !== null
        })
        const firstOverride = overrideRepeater.itemAt(0)
        verify(findVisualChild(firstOverride,
            "batchOverride_" + dialog.batchShots[0].id + "_visualType"))
        verify(findVisualChild(firstOverride,
            "batchOverride_" + dialog.batchShots[0].id + "_continuityIntent"))
        verify(dialog.batchOverrideFields.some(field => field.key === "cameraAngle"))
        verify(dialog.batchOverrideFields.some(field => field.key === "preferredReferenceElements"))
        compare(dialog.taskStatusLabel("succeeded", "episode"), "已完成")
        compare(dialog.taskStatusLabel("succeeded", "shot"), "待审核")
        compare(findChild(dialog, "prepareVideoGeneration").enabled, false)
        dialog.close()
    }

    function test_selectedContextAndReferenceCanBeInspectedBeforeSending() {
        const dialog = findChild(appWindow, "videoGenerationDialog")
        dialog.showShot(projectController.shots[0])
        verify(projectController.createVisualReference(projectController.scenes[0].id))
        const reference = projectController.visualReferences[0]
        verify(projectController.importVisualImage(
            projectController.visualReferenceSnapshot(reference.id), visualImageFixture, {}))
        dialog.referenceOptions = projectController.videoGenerationReferenceOptions()
        const imageReferenceIndex = dialog.referenceOptions.findIndex(
            item => item.mediaType === "image")
        verify(imageReferenceIndex >= 0)
        const imageReference = dialog.referenceOptions[imageReferenceIndex]
        verify(imageReference)
        const referenceRepeater = findChild(dialog, "videoGenerationReferenceRepeater")
        verify(referenceRepeater)
        tryVerify(function() { return referenceRepeater.itemAt(imageReferenceIndex) !== null })
        const previewButtonName = "previewVideoReference_" + imageReference.id
        const referenceRow = referenceRepeater.itemAt(imageReferenceIndex)
        const previewButton = findVisualChild(referenceRow, previewButtonName)
        verify(previewButton)
        previewButton.clicked()
        const imageDialog = findChild(dialog, "videoReferenceImagePreviewDialog")
        tryCompare(imageDialog, "opened", true)
        const previewImage = findChild(imageDialog, "videoReferenceImagePreview")
        tryCompare(previewImage, "status", Image.Ready, 5000)
        compare(dialog.referencePreviewTitle, imageReference.title)
        imageDialog.close()

        dialog.preview = {
            targetTitle: "镜头一",
            sources: [
                { type: "scriptBlocks", title: "关联剧本", content: {
                    paragraph: "本次已选的剧本段落。", projectId: "internal-project-id",
                    privateCacheKey: "internal-cache-value" } },
                { type: "bibleItems", title: "角色设定", content: {
                    appearance: "本次已选的角色外观。" } }
            ]
        }
        const toggleDetails = findChild(dialog, "toggleVideoSelectedContextDetails")
        verify(toggleDetails.visible)
        toggleDetails.clicked()
        const details = findChild(dialog, "videoSelectedContextDetails")
        verify(details.visible)
        verify(details.text.includes("本次已选的剧本段落。"))
        verify(details.text.includes("本次已选的角色外观。"))
        verify(details.text.includes("剧本段落：关联剧本"))
        verify(details.text.includes("段落内容：本次已选的剧本段落。"))
        verify(!details.text.includes("internal-project-id"))
        verify(!details.text.includes("privateCacheKey"))
        verify(!details.text.includes("internal-cache-value"))
        verify(!details.text.includes("{\""))
        verify(!details.text.includes("未选择的资料"))
        dialog.close()
    }

    function test_preflightWarningsSurviveReopenAndBatchHistory() {
        contextTestProfileId = aiSettingsController.upsertProfile({
            name: "预检恢复测试", capability: "video", protocol: "video_unverified",
            endpoint: "http://127.0.0.1:12345", model: "fixture-video",
            dataHandlingNote: "仅验证本地预览，不调用服务。"
        })
        verify(contextTestProfileId.length > 0)
        const dialog = findChild(appWindow, "videoGenerationDialog")
        dialog.showShot(projectController.shots[0])
        tryCompare(dialog, "opened", true)
        dialog.selectedProfileId = contextTestProfileId
        findChild(dialog, "videoGenerationPrompt").text = "主角转身。"
        findChild(dialog, "videoCandidateCount").value = 3
        dialog.preparePreview()
        verify(dialog.preview.valid, aiVideoGenerationController.errorMessage)
        const taskId = dialog.taskId
        compare(dialog.preview.preflight.candidateCount, 3)
        const warnings = dialog.preview.preflight.warnings
        verify(warnings.some(item => item.includes("取消能力")))
        const projectPath = projectController.currentProjectPath
        dialog.close()
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
        verify(projectController.openProject(projectPath))
        verify(dialog.showPreparedTask(taskId))
        compare(dialog.preview.preflight.warnings, warnings)
        const summary = findChild(dialog, "videoPreflightSummary")
        verify(summary.text.includes("取消能力"))
        verify(summary.text.includes("候选数量：3"))
        verify(summary.text.includes("额度或费用"))

        // 同场不同画格节奏产生的提示，恢复批次后须汇总而不能只取首镜头。
        dialog.returnToEditing()
        const scene = projectController.scenes[0]
        verify(projectController.createShot(scene.id))
        const nextShot = projectController.shots.find(item => item.id !== shotId)
        for (const shot of projectController.shots)
            verify(projectController.setShotContentStatus(shot.id, "confirmed"))
        const inputs = { prompt: "动态漫画", visualType: "dynamic_comic",
            contextOptions: {},
            desiredDurationSeconds: 5, candidateCount: 1,
            dynamicComicFrames: [{ durationSeconds: 5, motionElements: "转头" }] }
        const overrides = ({})
        overrides[nextShot.id] = { candidateCount: 2,
            dynamicComicFrames: [{ durationSeconds: 3, motionElements: "转头" }] }
        const batch = aiVideoGenerationController.prepareBatch(scene.id,
            contextTestProfileId, inputs, overrides, true)
        verify(batch.valid, aiVideoGenerationController.errorMessage)
        compare(batch.preflight.candidateCount, 3)
        verify(batch.preflight.warnings.some(item => item.includes("画格时长")))
        dialog.showExistingBatch(batch.taskId)
        verify(dialog.preview.preflight.warnings.some(item => item.includes("画格时长")))
        verify(summary.text.includes("候选数量：3"))
        verify(summary.text.includes("画格时长"))
        dialog.close()
    }

    function test_preflightAdjustmentIsVisibleAndLegacyWarningsRemainUnknown() {
        const dialog = findChild(appWindow, "videoGenerationDialog")
        dialog.showShot(projectController.shots[0])
        tryCompare(dialog, "opened", true)
        // 控制器的限制判断另有契约测试；此处验证失败响应在界面中可见且无法发送。
        dialog.preview = { valid: false, targetTitle: "站台远景",
            preflight: { valid: false, candidateCount: 2, adapterAvailable: true,
                blockers: ["目标时长超出服务上限。"],
                constraints: ["时长至多 30 秒", "每镜头候选至多 3 个"],
                adjustments: ["可拆分镜头，或调整至不超过 30 秒。"] } }
        const summary = findChild(dialog, "videoPreflightSummary")
        verify(summary.visible)
        verify(summary.text.includes("未通过镜头：站台远景"))
        verify(summary.text.includes("候选数量：2"))
        verify(summary.text.includes("服务限制：时长至多 30 秒；每镜头候选至多 3 个"))
        verify(summary.text.includes("调整建议：可拆分镜头，或调整至不超过 30 秒。"))
        verify(!findChild(dialog, "confirmVideoGeneration").enabled)
        const legacy = dialog.savedTaskPreview({ id: "old-task",
            contextManifestJson: JSON.stringify({ preflightUnknowns: [] }) })
        verify(legacy.valid)
        verify(legacy.preflight.unknowns.some(item => item.includes("旧任务未记录完整预检提示")))
        compare(legacy.preflight.candidateCount, null)
        dialog.close()
    }

    function test_referenceImageFromAnotherEpisodeCanBePreviewed() {
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
        verify(projectController.createProject("跨集参考预览", "", "series"))
        verify(projectController.createScene())
        verify(projectController.createVisualReference(projectController.scenes[0].id))
        const reference = projectController.visualReferences[0]
        verify(projectController.importVisualImage(
            projectController.visualReferenceSnapshot(reference.id), visualImageFixture, {}))
        verify(projectController.createEpisode("第二集"))
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        const secondEpisodeId = projectController.currentEpisodeId
        const dialog = findChild(appWindow, "videoGenerationDialog")
        dialog.showShot(projectController.shots[0])
        tryCompare(dialog, "opened", true)
        const index = dialog.referenceOptions.findIndex(item => item.referenceId === reference.id)
        verify(index >= 0)
        const repeater = findChild(dialog, "videoGenerationReferenceRepeater")
        tryVerify(function() { return repeater.itemAt(index) !== null })
        const button = findVisualChild(repeater.itemAt(index),
            "previewVideoReference_" + dialog.referenceOptions[index].id)
        verify(button)
        button.clicked()
        compare(dialog.localError, "")
        const previewDialog = findChild(dialog, "videoReferenceImagePreviewDialog")
        tryCompare(previewDialog, "opened", true)
        tryCompare(findChild(previewDialog, "videoReferenceImagePreview"), "status", Image.Ready, 5000)
        compare(projectController.currentEpisodeId, secondEpisodeId)
        previewDialog.close()
        dialog.close()
        compare(projectController.aiGenerationTasks.length, 0)
    }

    function test_individualContextExclusionSurvivesPreviewAndRegeneration() {
        verify(projectController.createBibleItem("character", "保留角色", "保留设定内容"))
        const keepId = projectController.bibleItems[0].id
        verify(projectController.createBibleItem("character", "排除角色", "待排除设定内容"))
        const excludedId = projectController.bibleItems.find(item => item.id !== keepId).id
        verify(projectController.setShotBibleReference(shotId, keepId, true))
        verify(projectController.setShotBibleReference(shotId, excludedId, true))
        const dialog = findChild(appWindow, "videoGenerationDialog")
        dialog.showShot(projectController.shots[0])
        tryCompare(dialog, "opened", true)
        const includeBible = findChild(dialog, "videoIncludeBible")
        includeBible.checked = true
        const repeater = findChild(dialog, "videoContextSourceRepeater")
        verify(repeater)
        const excludedIndex = dialog.contextSourceOptions().findIndex(item => item.id === excludedId)
        verify(excludedIndex >= 0)
        tryVerify(function() { return repeater.itemAt(excludedIndex) !== null })
        const sourceChoice = repeater.itemAt(excludedIndex)
        sourceChoice.forceActiveFocus()
        keyClick(Qt.Key_Space)
        compare(dialog.excludedSourceIds, [excludedId])
        compare(sourceChoice.checked, false)

        // 类别临时关闭再开启后，用户明确排除的单项仍不应重新选中。
        includeBible.checked = false
        includeBible.checked = true
        compare(dialog.inputValues().contextOptions.excludedSourceIds, [excludedId])
        contextTestProfileId = aiSettingsController.upsertProfile({
            name: "上下文预览测试", capability: "video", protocol: "video_unverified",
            endpoint: "http://127.0.0.1:12345", model: "fixture-video",
            dataHandlingNote: "仅验证本地预览，不调用服务。"
        })
        verify(contextTestProfileId.length > 0)
        dialog.selectedProfileId = contextTestProfileId
        findChild(dialog, "videoGenerationPrompt").text = "主角转身。"
        dialog.preparePreview()
        verify(dialog.preview.valid, aiVideoGenerationController.errorMessage)
        const preparedId = dialog.taskId
        verify(preparedId.length > 0)
        verify(dialog.preview.sources.some(source => source.id === keepId))
        verify(!dialog.preview.sources.some(source => source.id === excludedId))
        verify(dialog.selectedContextPreviewText().includes("保留设定内容"))
        verify(!dialog.selectedContextPreviewText().includes("待排除设定内容"))
        dialog.returnToEditing()
        dialog.showShotFromTask(projectController.shots[0], preparedId)
        compare(dialog.excludedSourceIds, [excludedId])
        verify(dialog.inputValues().contextOptions.includeBible)
        const retryId = aiVideoGenerationController.prepareRetry(preparedId)
        verify(retryId.length > 0, aiVideoGenerationController.errorMessage)
        verify(dialog.showPreparedTask(retryId))
        compare(dialog.excludedSourceIds, [excludedId])
        compare(dialog.preview.preflight.adapterAvailable, false)
        verify(!dialog.preview.sources.some(source => source.id === excludedId))
        dialog.returnToEditing()

        // 场次批量清单汇总各镜头来源，重复资料只提供一个选择。
        const scene = projectController.scenes[0]
        verify(projectController.createShot(scene.id))
        const nextId = projectController.shots.find(shot => shot.id !== shotId).id
        verify(projectController.setShotBibleReference(nextId, keepId, true))
        verify(projectController.setShotBibleReference(nextId, excludedId, true))
        dialog.showScene(scene)
        includeBible.checked = true
        compare(dialog.contextSourceOptions().filter(source => source.id === keepId).length, 1)
        dialog.selectContextSource(excludedId, false)
        for (const shot of projectController.shots) {
            const snapshot = projectController.videoGenerationSnapshot(shot.id,
                dialog.inputValues().contextOptions)
            verify(snapshot.valid)
            verify(snapshot.baseline.selectedContext.some(source => source.id === keepId))
            verify(!snapshot.baseline.selectedContext.some(source => source.id === excludedId))
        }
        for (const shot of projectController.shots)
            verify(projectController.setShotContentStatus(shot.id, "confirmed"))
        // 返回批次历史后仍须能逐镜头检查原来批准的文字资料和服务范围。
        const batchInputs = Object.assign(dialog.inputValues(), { prompt: "主角转身。" })
        const batch = aiVideoGenerationController.prepareBatch(scene.id,
            contextTestProfileId, batchInputs, {}, true)
        verify(batch.valid, aiVideoGenerationController.errorMessage)
        dialog.showExistingBatch(batch.taskId)
        compare(dialog.preview.children.length, 2)
        compare(dialog.preview.preflight.service, "上下文预览测试")
        compare(dialog.preview.preflight.networkScope, "local")
        compare(dialog.preview.preflight.adapterAvailable, false)
        verify(dialog.selectedContextPreviewText().includes("保留设定内容"))
        verify(!dialog.selectedContextPreviewText().includes("待排除设定内容"))
        dialog.returnToEditing()
        dialog.showShot(projectController.shots[0])
        compare(dialog.excludedSourceIds, [])
        dialog.close()
    }

    function test_dynamicComicFramesAreEditable() {
        const dialog = findChild(appWindow, "videoGenerationDialog")
        dialog.showShot(projectController.shots[0])
        const visualType = findChild(dialog, "videoVisualType")
        visualType.currentIndex = 3
        dialog.referenceOptions = [
            { id: "image-a", title: "画格图片 A", mediaType: "image" },
            { id: "image-b", title: "画格图片 B", mediaType: "image" },
            { id: "video-a", title: "视频参考", mediaType: "video" }
        ]
        const addFrame = findChild(dialog, "addDynamicComicFrame")
        verify(addFrame)
        addFrame.clicked()
        compare(dialog.dynamicComicFrames.length, 1)
        compare(dialog.dynamicComicFrames[0].durationSeconds, 3)

        const frameRepeater = findChild(dialog, "dynamicComicFrameRepeater")
        verify(frameRepeater)
        tryVerify(function() { return frameRepeater.itemAt(0) !== null })
        let frameReference = findVisualChild(frameRepeater.itemAt(0),
            "dynamicComicFrameReference_0")
        tryVerify(function() { return frameReference !== null })
        compare(frameReference.model.length, 3)
        compare(frameReference.model[1].value, "image-a")
        compare(frameReference.model[2].value, "image-b")
        frameReference.currentIndex = 1
        frameReference.activated(1)
        compare(dialog.dynamicComicFrames[0].referenceAssetId, "image-a")
        compare(dialog.selectedReferenceIds, ["image-a"])

        frameReference = findVisualChild(frameRepeater.itemAt(0),
            "dynamicComicFrameReference_0")
        frameReference.currentIndex = 2
        frameReference.activated(2)
        compare(dialog.dynamicComicFrames[0].referenceAssetId, "image-b")
        compare(dialog.selectedReferenceIds, ["image-b"])

        frameReference = findVisualChild(frameRepeater.itemAt(0),
            "dynamicComicFrameReference_0")
        frameReference.currentIndex = 0
        frameReference.activated(0)
        compare(dialog.dynamicComicFrames[0].referenceAssetId, "")
        compare(dialog.selectedReferenceIds, [])

        verify(dialog.setDynamicComicFrameReference(0, "image-b"))
        dialog.toggleReference("image-b", true)
        verify(dialog.removeDynamicComicFrame(0))
        compare(dialog.dynamicComicFrames.length, 0)
        compare(dialog.selectedReferenceIds, ["image-b"])
        dialog.close()
    }

    function test_candidateReviewExplainsRetentionAndSupportsSequentialComparison() {
        reviewDialog = reviewComponent.createObject(appWindow.contentItem)
        verify(reviewDialog)
        reviewDialog.showShot(projectController.shots[0])
        reviewDialog.candidates = [
            { id: "candidate-1", taskId: "task-1", format: "mp4",
                durationMilliseconds: 5000, audioStatus: "unknown",
                reviewStatus: "pending", generatedAt: "2026-12-04T00:00:00Z",
                targetTitle: "镜头一", serviceName: "测试视频服务", model: "video-test",
                requestText: "角色回头并停顿", contextSourceSummary: "角色设定",
                referenceSummary: "角色立绘（图片；来源/授权：未知，需核实）",
                metadata: {},
                networkScope: "external", authorizationState: "authorized",
                authorizationCheckedAt: "2026-12-04T00:00:00Z", rightsStatus: "unknown" },
            { id: "candidate-2", taskId: "task-2", format: "mov",
                durationMilliseconds: 7000, audioStatus: "silent",
                reviewStatus: "alternate", generatedAt: "2026-12-04T00:01:00Z",
                targetTitle: "镜头一", serviceName: "测试视频服务", model: "video-test",
                requestText: "角色转身", contextSourceSummary: "角色设定",
                referenceSummary: "角色立绘（图片；来源/授权：未知，需核实）",
                metadata: {},
                networkScope: "external", authorizationState: "authorized",
                authorizationCheckedAt: "2026-12-04T00:00:00Z", rightsStatus: "unknown" }
        ]
        verify(findChild(reviewDialog, "videoCandidateRetentionPolicy"))
        verify(findChild(reviewDialog, "videoCandidateSequentialComparison"))
        const candidateList = findChild(reviewDialog, "videoCandidateList")
        tryVerify(function() { return candidateList.itemAtIndex(0) !== null })
        const firstCandidate = candidateList.itemAtIndex(0)
        const origin = findVisualChild(firstCandidate, "videoCandidateOrigin_candidate-1")
        verify(origin.text.includes("镜头一") && origin.text.includes("已授权")
            && origin.text.includes("未知，需核实") && !origin.text.includes("unknown"))
        verify(findVisualChild(firstCandidate, "videoCandidateRequest_candidate-1")
            .text.includes("角色回头并停顿"))
        verify(findVisualChild(firstCandidate, "videoCandidateContext_candidate-1")
            .text.includes("角色设定") && findVisualChild(firstCandidate,
                "videoCandidateContext_candidate-1").text.includes("角色立绘"))
        compare(reviewDialog.contextSourceTitle({ type: "bibleItems", id: "internal-bible-id" }),
                "创作设定")
        compare(reviewDialog.contextSourceTitle({ type: "scriptBlocks", title: "对白段落",
                                                   id: "internal-script-id" }), "对白段落")
        compare(reviewDialog.referenceSummary({ mediaType: "image", id: "internal-image-id",
                                                rightsStatus: "licensed" }),
                "未命名参考（图片；来源/授权：已获授权）")
        verify(!reviewDialog.referenceSummary({ mediaType: "video", id: "internal-video-id" })
            .includes("internal-video-id"))
        const start = findChild(reviewDialog, "startVideoCandidateComparison")
        verify(start.visible)
        start.clicked()
        compare(reviewDialog.comparisonIndex, 0)
        const next = findChild(reviewDialog, "nextVideoComparisonCandidate")
        verify(next.enabled)
        next.clicked()
        compare(reviewDialog.comparisonIndex, 1)
        compare(findChild(reviewDialog, "nextVideoComparisonCandidate").enabled, false)
        findChild(reviewDialog, "previousVideoComparisonCandidate").clicked()
        compare(reviewDialog.comparisonIndex, 0)

        const partialReference = findVisualChild(candidateList.itemAtIndex(0),
            "partialReferenceVideoCandidate_candidate-1")
        verify(partialReference)
        partialReference.clicked()
        const partialDialog = findChild(reviewDialog, "partialVideoReferenceDialog")
        tryCompare(partialDialog, "opened", true)
        const savePartialReference = findChild(partialDialog,
            "saveVideoCandidatePartialReference")
        verify(savePartialReference)
        compare(savePartialReference.enabled, false)
        verify(findChild(partialDialog, "partialReferenceGuidance"))
        const aspectRepeater = findChild(partialDialog, "partialReferenceAspectRepeater")
        verify(aspectRepeater)
        tryVerify(function() { return aspectRepeater.itemAt(0) !== null })
        const characterAspect = findVisualChild(aspectRepeater.itemAt(0),
            "partialReferenceAspect_character")
        verify(characterAspect)
        characterAspect.checked = true
        characterAspect.toggled()
        compare(reviewDialog.selectedPartialReferenceAspects, ["character"])
        compare(savePartialReference.enabled, true)
        partialDialog.close()

        const intentionalButton = findVisualChild(candidateList.itemAtIndex(0),
            "intentionalContinuityVideoCandidate_candidate-1")
        verify(intentionalButton)
        intentionalButton.clicked()
        const continuityDialog = findChild(reviewDialog,
            "videoCandidateContinuityReviewDialog")
        tryCompare(continuityDialog, "opened", true)
        const reason = findChild(continuityDialog, "videoCandidateContinuityReason")
        verify(reason)
        const saveContinuity = findChild(continuityDialog,
            "saveVideoCandidateContinuityReview")
        compare(saveContinuity.enabled, false)
        reviewDialog.continuityReviewReason = "本场时间跳转到数年后，人物和服装变化是有意安排。"
        compare(saveContinuity.enabled, true)
        continuityDialog.close()
    }
}
