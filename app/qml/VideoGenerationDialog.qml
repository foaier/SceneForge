import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "videoGenerationDialog"
    required property var projects
    required property var generationController
    required property var settingsController
    property string shotId: ""
    property string shotTitle: ""
    property string selectedProfileId: ""
    property var videoProfiles: []
    property var referenceOptions: []
    property var selectedReferenceIds: []
    property var manuallySelectedReferenceIds: []
    property var excludedSourceIds: []
    property int contextRevision: 0
    property var dynamicComicFrames: []
    property var preview: ({})
    property string taskId: ""
    property string preparedPrompt: ""
    property string localError: ""
    property bool selectedContextDetailsExpanded: false
    property string referencePreviewTitle: ""
    property url referencePreviewSource: ""
    property bool taskRunning: false
    property bool batchMode: false
    property string sceneId: ""
    property var batchShots: []
    property var shotOverrides: ({})
    property var batchTaskStates: []
    property var taskHistory: []
    property bool showTaskHistory: false
    readonly property var batchOverrideFields: [
        { key: "prompt", label: qsTr("生成要求") },
        { key: "continuityChangeNote", label: qsTr("有意变化说明") },
        { key: "subject", label: qsTr("主体") },
        { key: "action", label: qsTr("动作") },
        { key: "expression", label: qsTr("表情与姿态") },
        { key: "environment", label: qsTr("环境") },
        { key: "framing", label: qsTr("景别与构图") },
        { key: "cameraAngle", label: qsTr("机位") },
        { key: "cameraMovement", label: qsTr("镜头运动") },
        { key: "emotion", label: qsTr("情绪") },
        { key: "pace", label: qsTr("节奏") },
        { key: "visualStyle", label: qsTr("视觉风格") },
        { key: "preserveElements", label: qsTr("保留元素") },
        { key: "avoidElements", label: qsTr("避免元素") },
        { key: "preferredReferenceElements", label: qsTr("优先参考") },
        { key: "motionElements", label: qsTr("运动元素") },
        { key: "stillElements", label: qsTr("静止元素") },
        { key: "aspectRatio", label: qsTr("画幅") },
        { key: "resolution", label: qsTr("分辨率") }
    ]
    signal reviewShotRequested(var shot)

    readonly property bool batchStoryboardConfirmed: batchShots.length > 0
        && batchShots.every(shot => shot.contentStatus === "confirmed")
    signal requestSettings()

    title: (batchMode ? qsTr("批量生成视频 · %1") : qsTr("生成视频 · %1")).arg(shotTitle)
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(820, parent.width - 32)
    height: Math.min(820, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function refreshProfiles() {
        const profiles = []
        for (const item of settingsController.profiles) {
            if (item.capability === "video") profiles.push(item)
        }
        videoProfiles = profiles
        let found = false
        for (const item of profiles) if (item.id === selectedProfileId) found = true
        if (!found) {
            selectedProfileId = settingsController.defaultVideoServiceId
            if (!selectedProfileId && profiles.length) selectedProfileId = profiles[0].id
        }
    }

    function referenceScopeSummary(aspectKeys) {
        const labels = {
            character: qsTr("角色"), costume: qsTr("服装"), action: qsTr("动作"),
            expression: qsTr("表情"), composition: qsTr("构图"), camera: qsTr("镜头运动"),
            environment: qsTr("环境"), lighting: qsTr("光线"), color: qsTr("色彩"),
            style: qsTr("画风")
        }
        return (aspectKeys || []).map(key => labels[key] || key).join("、")
    }

    function selectedContextPreviewText() {
        const children = dialog.preview.children || []
        const groups = children.length > 0
            ? children.map(child => ({ title: child.title, sources: child.sources || [] }))
            : [{ title: dialog.preview.targetTitle || dialog.shotTitle,
                 sources: dialog.preview.sources || [] }]
        return groups.map(group => {
            const details = dialog.generationController.summarizeContextSources(group.sources)
            return (group.title ? group.title + "\n" : "") + details
        }).filter(text => !!text).join("\n\n")
    }

    function previewReferenceImage(reference) {
        if (!reference || reference.mediaType !== "image" || !reference.referenceId) {
            localError = qsTr("该参考不是可预览的本地图片。")
            return false
        }
        const source = projects.visualImageUrl(reference.referenceId, reference.id)
        if (!source || !source.toString()) {
            localError = qsTr("参考图片缺失或路径校验失败，无法预览。")
            return false
        }
        referencePreviewTitle = reference.title || qsTr("视觉参考图片")
        referencePreviewSource = source
        localError = ""
        referenceImagePreviewDialog.open()
        return true
    }

    function showShot(shot) {
        resetInputs()
        batchMode = false
        shotId = shot.id || ""
        shotTitle = shot.title || ""
        taskId = ""
        preview = ({})
        localError = ""
        selectedReferenceIds = []
        manuallySelectedReferenceIds = []
        referenceOptions = projects.videoGenerationReferenceOptions()
        refreshProfiles()
        promptField.text = shot.description || (shot.design || {}).action || ""
        open()
        promptField.forceActiveFocus()
    }

    function showShotFromTask(shot, sourceTaskId) {
        showShot(shot)
        const sourceTask = projects.aiTask(sourceTaskId)
        let manifest = ({})
        try {
            manifest = JSON.parse(sourceTask.contextManifestJson || "{}")
        } catch (error) {
            localError = qsTr("原生成记录无法读取；已打开空白输入供你编辑。")
            return
        }
        const request = manifest.request || ({})
        const fields = [
            [promptField, request.prompt], [subjectField, request.subject],
            [continuityChangeNoteField, request.continuityChangeNote],
            [actionField, request.action], [expressionField, request.expression],
            [environmentField, request.environment], [framingField, request.framing],
            [cameraAngleField, request.cameraAngle],
            [cameraField, request.cameraMovement], [emotionField, request.emotion],
            [paceField, request.pace], [styleField, request.visualStyle],
            [preserveField, request.preserveElements], [avoidField, request.avoidElements],
            [preferredReferenceField, request.preferredReferenceElements],
            [motionField, request.motionElements], [stillField, request.stillElements]
        ]
        for (const entry of fields) entry[0].text = entry[1] || ""
        for (let i = 0; i < visualType.count; ++i) {
            if (visualType.model[i].value === request.visualType) visualType.currentIndex = i
        }
        continuityIntent.currentIndex = request.continuityIntent === "intentional_change" ? 1 : 0
        duration.value = request.desiredDurationSeconds || 0
        candidateCount.value = request.candidateCount || 1
        const ratioIndex = ["未指定", "9:16", "16:9", "1:1", "4:3", "3:4"]
            .indexOf(request.aspectRatio || "")
        aspectRatio.currentIndex = ratioIndex < 0 ? 0 : ratioIndex
        const resolutionIndex = ["未指定", "720p", "1080p", "2K", "4K"]
            .indexOf(request.resolution || "")
        resolution.currentIndex = resolutionIndex < 0 ? 0 : resolutionIndex
        const options = manifest.contextOptions || ({})
        includeBrief.checked = !!options.includeBrief
        includeScene.checked = options.includeScene !== false
        includeShot.checked = options.includeShot !== false
        includeScript.checked = !!options.includeScript
        includeBible.checked = !!options.includeBible
        excludedSourceIds = options.excludedSourceIds || []
        selectedReferenceIds = manifest.referenceAssetIds || []
        manuallySelectedReferenceIds = selectedReferenceIds.slice()
        dynamicComicFrames = request.dynamicComicFrames || []
        const originalProfile = videoProfiles.find(item => item.id === sourceTask.serviceId)
        if (originalProfile) selectedProfileId = originalProfile.id
        preparedPrompt = ""
        preview = ({})
        localError = ""
        promptField.forceActiveFocus()
    }

    function savedTaskPreview(task) {
        let manifest = ({})
        try {
            manifest = JSON.parse(task.contextManifestJson || "{}")
        } catch (error) {
            localError = qsTr("尝试记录无法读取。")
            return { valid: false }
        }
        const unknowns = (manifest.preflightUnknowns || []).slice()
        if (!Array.isArray(manifest.preflightWarnings)
            || !Array.isArray(manifest.preflightAdjustments)
            || !Array.isArray(manifest.preflightConstraints))
            unknowns.push(qsTr("旧任务未记录完整预检提示，请重新准备以核对当前限制。"))
        const savedPreflight = {
            valid: true,
            adapterAvailable: generationController.videoTaskAdapterAvailable(task.id),
            service: task.serviceName,
            model: task.model,
            networkScope: manifest.networkScope || "external",
            dataHandlingNote: manifest.dataHandlingNote || "",
            constraintsSource: (manifest.serviceConstraints || ({})).source || "",
            referenceCount: (manifest.references || []).length,
            candidateCount: (manifest.request || ({})).candidateCount || null,
            constraints: manifest.preflightConstraints || [],
            unknowns: unknowns,
            warnings: manifest.preflightWarnings || [],
            adjustments: manifest.preflightAdjustments || []
        }
        return { valid: true, taskId: task.id, title: task.targetTitle,
            targetTitle: task.targetTitle, shotId: task.targetId, requestText: task.requestText,
            preflight: savedPreflight, sources: manifest.selectedContext || [],
            references: manifest.references || [] }
    }

    function showPreparedTask(preparedId) {
        const task = projects.aiTask(preparedId)
        const shot = projects.shots.find(item => item.id === task.targetId)
        if (!shot) {
            localError = qsTr("原镜头已不存在，不能提交这次尝试。")
            return false
        }
        showShotFromTask(shot, preparedId)
        const savedPreview = savedTaskPreview(task)
        if (!savedPreview.valid) return false
        taskId = preparedId
        preparedPrompt = promptField.text
        preview = savedPreview
        localError = ""
        return true
    }

    function resetInputs() {
        // 每次打开都从当前目标开始，避免上一镜头的服务要求悄悄带入本次生成。
        for (const field of [subjectField, actionField, expressionField, environmentField,
                framingField, cameraAngleField, cameraField, emotionField, paceField, styleField, preserveField,
                avoidField, preferredReferenceField, motionField, stillField,
                continuityChangeNoteField]) field.text = ""
        visualType.currentIndex = 0
        continuityIntent.currentIndex = 0
        duration.value = 0
        candidateCount.value = 1
        aspectRatio.currentIndex = 0
        resolution.currentIndex = 0
        includeBrief.checked = false
        includeScene.checked = true
        includeShot.checked = true
        includeScript.checked = false
        includeBible.checked = false
        storyboardConfirmed.checked = false
        dynamicComicFrames = []
        selectedReferenceIds = []
        manuallySelectedReferenceIds = []
        shotOverrides = ({})
        excludedSourceIds = []
        selectedContextDetailsExpanded = false
        taskRunning = false
    }

    function showScene(scene) {
        showShot({ id: "", title: scene.title, description: "" })
        batchMode = true
        sceneId = scene.id
        batchShots = projects.shots.filter(item => item.sceneId === scene.id)
    }

    function setShotOverride(id, key, value) {
        const overrides = Object.assign({}, shotOverrides)
        overrides[id] = Object.assign({}, overrides[id] || ({}))
        if (value) overrides[id][key] = value
        else delete overrides[id][key]
        shotOverrides = overrides
    }

    function updateDynamicComicFrame(frameIndex, key, value) {
        const frames = dynamicComicFrames.slice()
        frames[frameIndex] = Object.assign({}, frames[frameIndex] || ({}))
        frames[frameIndex][key] = value
        dynamicComicFrames = frames
    }

    function refreshBatchStatus() {
        if (!batchMode || !taskId) {
            batchTaskStates = []
            return
        }
        const parentTask = projects.aiTask(taskId)
        let childIds = []
        try {
            childIds = JSON.parse(parentTask.contextManifestJson || "{}").videoTask.childTaskIds || []
        } catch (error) {
            childIds = []
        }
        batchTaskStates = childIds.map(id => {
            const task = projects.aiTask(id)
            const parentRunning = parentTask.status === "running"
            const displayStatus = parentRunning && task.status === "awaiting_confirmation"
                ? "queued" : task.status
            return { id: id, shotId: task.targetId, title: task.targetTitle,
                status: task.status, displayStatus: displayStatus, error: task.errorMessage,
                candidates: projects.aiVideoCandidates(id).length }
        })
    }

    function refreshTaskHistory() {
        taskHistory = projects.aiGenerationTasks.filter(
            task => task.operation === "video_generate").map(task => ({
                id: task.id, title: task.targetTitle || task.targetId,
                targetId: task.targetId, targetType: task.targetType,
                status: task.status, error: task.errorMessage,
                candidates: projects.aiVideoCandidates(task.id).length
            }))
    }

    function taskStatusLabel(status, targetType) {
        if (targetType === "episode" && status === "succeeded") return qsTr("已完成")
        const labels = {
            awaiting_confirmation: qsTr("待确认"), queued: qsTr("排队中"),
            running: qsTr("生成中"), succeeded: qsTr("待审核"),
            partial_success: qsTr("部分完成"), failed: qsTr("失败"),
            cancelled: qsTr("已取消"), interrupted: qsTr("已中断"),
            accepted: qsTr("已采用"), alternate: qsTr("备选"), rejected: qsTr("已拒绝")
        }
        return labels[status] || status || qsTr("未知")
    }

    function showExistingBatch(batchTaskId) {
        const task = projects.aiTask(batchTaskId)
        let manifest = ({})
        try {
            manifest = JSON.parse(task.contextManifestJson || "{}")
        } catch (error) {
            localError = qsTr("无法读取批次记录。")
            return
        }
        batchMode = true
        sceneId = manifest.sceneId || ""
        shotTitle = task.targetTitle || qsTr("视频批次")
        taskId = batchTaskId
        batchShots = projects.shots.filter(item => item.sceneId === sceneId)
        const childIds = manifest.videoTask ? manifest.videoTask.childTaskIds || [] : []
        const children = []
        const references = []
        const referenceIds = new Set()
        const unknowns = new Set()
        const warnings = new Set()
        const constraints = new Set()
        const adjustments = new Set()
        let candidateCount = 0
        let candidateCountKnown = true
        let adapterAvailable = childIds.length > 0
        for (const id of childIds) {
            const child = projects.aiTask(id)
            const childPreview = savedTaskPreview(child)
            if (!childPreview.valid) return
            children.push(childPreview)
            for (const reference of childPreview.references) {
                if (!referenceIds.has(reference.id)) {
                    referenceIds.add(reference.id)
                    references.push(reference)
                }
            }
            for (const unknown of childPreview.preflight.unknowns) unknowns.add(unknown)
            for (const warning of childPreview.preflight.warnings) warnings.add(warning)
            for (const constraint of childPreview.preflight.constraints) constraints.add(constraint)
            for (const adjustment of childPreview.preflight.adjustments) adjustments.add(adjustment)
            if (childPreview.preflight.candidateCount > 0)
                candidateCount += childPreview.preflight.candidateCount
            else candidateCountKnown = false
            if (child.status === "awaiting_confirmation"
                && !childPreview.preflight.adapterAvailable) adapterAvailable = false
        }
        const preflight = Object.assign({}, children.length ? children[0].preflight : ({}), {
            valid: true, adapterAvailable: adapterAvailable,
            referenceCount: references.length, unknowns: Array.from(unknowns),
            warnings: Array.from(warnings), adjustments: Array.from(adjustments),
            constraints: Array.from(constraints),
            candidateCount: candidateCountKnown ? candidateCount : null
        })
        preview = { valid: true, taskId: batchTaskId,
            requestText: task.requestText, children: children, references: references,
            preflight: preflight }
        taskRunning = generationController.busy
        localError = ""
        showTaskHistory = false
        selectedContextDetailsExpanded = false
        refreshBatchStatus()
        open()
    }

    function selectedReferences() {
        const result = []
        for (const id of selectedReferenceIds) result.push(id)
        return result
    }

    function syncDynamicComicReferenceSelection() {
        const ids = []
        for (const id of manuallySelectedReferenceIds) {
            if (ids.indexOf(id) < 0) ids.push(id)
        }
        for (const frame of dynamicComicFrames) {
            const id = frame.referenceAssetId || ""
            if (id && ids.indexOf(id) < 0) ids.push(id)
        }
        selectedReferenceIds = ids
    }

    function toggleReference(id, checked) {
        const manualIds = manuallySelectedReferenceIds.slice()
        const manualIndex = manualIds.indexOf(id)
        const usedByFrame = dynamicComicFrames.some(frame => frame.referenceAssetId === id)
        if (!checked && usedByFrame) {
            localError = qsTr("该图片仍被动态漫画画格引用；请先移除画格关联。")
            return
        }
        if (checked && manualIndex < 0) manualIds.push(id)
        if (!checked && manualIndex >= 0) manualIds.splice(manualIndex, 1)
        manuallySelectedReferenceIds = manualIds
        syncDynamicComicReferenceSelection()
        localError = ""
    }

    function setDynamicComicFrameReference(frameIndex, assetId) {
        const frames = dynamicComicFrames.slice()
        if (frameIndex < 0 || frameIndex >= frames.length) return false
        const asset = assetId ? referenceOptions.find(item => item.id === assetId) : null
        if (assetId && (!asset || asset.mediaType !== "image")) {
            localError = qsTr("画格参考必须是可用的图片素材。")
            return false
        }
        const nextIds = manuallySelectedReferenceIds.slice()
        for (let index = 0; index < frames.length; ++index) {
            const id = index === frameIndex ? (assetId || "")
                : (frames[index].referenceAssetId || "")
            if (id && nextIds.indexOf(id) < 0) nextIds.push(id)
        }
        if (nextIds.length > 8) {
            localError = qsTr("图片参考最多选择 8 项；请先移除不需要的参考。")
            return false
        }
        frames[frameIndex] = Object.assign({}, frames[frameIndex] || ({}), {
            referenceAssetId: assetId || "",
            referenceAssetTitle: asset ? asset.title : ""
        })
        dynamicComicFrames = frames
        syncDynamicComicReferenceSelection()
        localError = ""
        return true
    }

    function removeDynamicComicFrame(frameIndex) {
        const frames = dynamicComicFrames.slice()
        if (frameIndex < 0 || frameIndex >= frames.length) return false
        frames.splice(frameIndex, 1)
        dynamicComicFrames = frames
        syncDynamicComicReferenceSelection()
        return true
    }

    function contextOptions(includeExclusions) {
        return {
            includeBrief: includeBrief.checked,
            includeScene: includeScene.checked,
            includeShot: includeShot.checked,
            includeScript: includeScript.checked,
            includeBible: includeBible.checked,
            excludedSourceIds: includeExclusions ? excludedSourceIds.slice() : []
        }
    }

    function contextSourceOptions() {
        const options = contextOptions(false)
        const targets = batchMode
            ? projects.shots.filter(shot => shot.sceneId === sceneId).map(shot => shot.id)
            : (shotId ? [shotId] : [])
        const sources = []
        const seen = new Set()
        for (const targetId of targets) {
            const snapshot = projects.videoGenerationSnapshot(targetId, options)
            if (!snapshot.valid) continue
            for (const source of snapshot.baseline.selectedContext || []) {
                const key = source.type + ":" + source.id
                if (seen.has(key)) continue
                seen.add(key)
                sources.push(source)
            }
        }
        return sources
    }

    function selectContextSource(id, included) {
        const excluded = excludedSourceIds.filter(sourceId => sourceId !== id)
        if (!included) excluded.push(id)
        excludedSourceIds = excluded
    }

    function inputValues() {
        return {
            prompt: promptField.text,
            visualType: visualType.currentValue,
            continuityIntent: continuityIntent.currentValue,
            continuityChangeNote: continuityIntent.currentValue === "intentional_change"
                ? continuityChangeNoteField.text : "",
            subject: subjectField.text,
            action: actionField.text,
            expression: expressionField.text,
            environment: environmentField.text,
            framing: framingField.text,
            cameraAngle: cameraAngleField.text,
            cameraMovement: cameraField.text,
            emotion: emotionField.text,
            pace: paceField.text,
            visualStyle: styleField.text,
            preserveElements: preserveField.text,
            avoidElements: avoidField.text,
            preferredReferenceElements: preferredReferenceField.text,
            motionElements: motionField.text,
            stillElements: stillField.text,
            dynamicComicFrames: dynamicComicFrames,
            aspectRatio: aspectRatio.selectedValue,
            resolution: resolution.selectedValue,
            desiredDurationSeconds: duration.value,
            candidateCount: candidateCount.value,
            referenceAssetIds: selectedReferences(),
            contextOptions: Object.assign(contextOptions(true), {
                referenceAssetIds: selectedReferences()
            })
        }
    }

    function preparePreview() {
        const result = batchMode
            ? generationController.prepareBatch(sceneId, selectedProfileId, inputValues(),
                                                shotOverrides, storyboardConfirmed.checked)
            : generationController.prepareTask(shotId, selectedProfileId, inputValues())
        preview = result || ({})
        taskId = result && result.taskId ? result.taskId : ""
        refreshBatchStatus()
        preparedPrompt = promptField.text
        localError = result && result.error ? result.error : generationController.errorMessage
    }

    function confirmSend() {
        if (!taskId) return
        if (batchMode) {
            if (!generationController.submitPreparedBatch(taskId)) {
                localError = generationController.errorMessage
                return
            }
            taskRunning = true
            localError = ""
            showTaskHistory = true
            refreshTaskHistory()
            return
        }
        if (promptField.text !== preparedPrompt &&
            !generationController.updatePreparedPrompt(taskId, promptField.text)) {
            localError = generationController.errorMessage
            return
        }
        if (promptField.text !== preparedPrompt) {
            preparedPrompt = promptField.text
            const updated = projects.aiTask(taskId)
            preview = Object.assign({}, preview, { requestText: updated.requestText })
        }
        if (!generationController.submitPreparedTask(taskId)) {
            localError = generationController.errorMessage
            return
        }
        taskRunning = true
        localError = ""
    }

    function prepareRetry() {
        if (!taskId) return
        const retryId = generationController.prepareRetry(taskId)
        if (!retryId) {
            localError = generationController.errorMessage
            return
        }
        showPreparedTask(retryId)
    }

    function returnToEditing() {
        if (taskId && !taskRunning) generationController.cancelTask(taskId)
        taskId = ""
        preview = ({})
        preparedPrompt = ""
        localError = ""
    }

    Connections {
        target: dialog.settingsController
        function onProfilesChanged() { dialog.refreshProfiles() }
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { ++dialog.contextRevision }
        function onProjectChanged() { ++dialog.contextRevision }
        function onEpisodeChanged() { ++dialog.contextRevision }
        function onAiGenerationTasksChanged() {
            dialog.refreshBatchStatus()
            if (dialog.showTaskHistory) dialog.refreshTaskHistory()
        }
    }
    Connections {
        target: dialog.generationController
        function onStateChanged() {
            if (dialog.taskRunning && !dialog.generationController.busy) dialog.taskRunning = false
            dialog.localError = dialog.generationController.errorMessage
            if (!dialog.localError && !dialog.taskRunning)
                statusLabel.text = dialog.generationController.statusMessage
            dialog.refreshBatchStatus()
        }
        function onProgressChanged(taskId, progress, status) {
            if (taskId !== dialog.taskId) return
            statusLabel.text = qsTr("服务任务：%1%2")
                .arg(status).arg(progress >= 0 ? qsTr(" · %1%").arg(Math.round(progress * 100)) : "")
        }
    }

    contentItem: ColumnLayout {
        spacing: 10

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.vertical.policy: ScrollBar.AsNeeded
            ColumnLayout {
                width: parent.width
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    text: qsTr("先检查发送预览，再由你确认。生成片段保存为待审核候选；不会自动替换正式镜头。")
                    color: "#B8BBC1"
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("视频服务") }
                    ComboBox {
                        id: profileBox
                        objectName: "videoGenerationProfile"
                        Layout.fillWidth: true
                        enabled: !dialog.taskId
                        model: dialog.videoProfiles
                        textRole: "name"
                        valueRole: "id"
                        currentIndex: {
                            for (let i = 0; i < model.length; ++i)
                                if (model[i].id === dialog.selectedProfileId) return i
                            return -1
                        }
                        onActivated: dialog.selectedProfileId = currentValue
                    }
                    Button {
                        objectName: "configureVideoServices"
                        text: qsTr("配置服务…")
                        onClicked: dialog.requestSettings()
                    }
                }

                ComboBox {
                    id: visualType
                    objectName: "videoVisualType"
                    Layout.fillWidth: true
                    enabled: !dialog.taskId
                    textRole: "text"
                    valueRole: "value"
                    model: [
                        { text: qsTr("实拍感"), value: "live_action" },
                        { text: qsTr("二维动画"), value: "animation_2d" },
                        { text: qsTr("三维动画"), value: "animation_3d" },
                        { text: qsTr("动态漫画"), value: "dynamic_comic" }
                    ]
                }

                TextArea {
                    id: promptField
                    objectName: "videoGenerationPrompt"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 92
                    Accessible.name: qsTr("视频生成要求")
                    placeholderText: qsTr("描述这一镜头要表现什么")
                    enabled: !dialog.batchMode || !dialog.taskId
                    wrapMode: TextEdit.Wrap
                }

                GroupBox {
                    objectName: "videoBatchOverrides"
                    title: qsTr("逐镜头覆盖（留空沿用公共要求）")
                    Layout.fillWidth: true
                    visible: dialog.batchMode
                    enabled: !dialog.taskId
                    ColumnLayout {
                        anchors.fill: parent
                        Label {
                            objectName: "videoBatchStoryboardSummary"
                            Layout.fillWidth: true
                            text: dialog.batchStoryboardConfirmed
                                ? qsTr("本场 %1 个镜头均已确认。")
                                    .arg(dialog.batchShots.length)
                                : qsTr("本场 %1 个镜头中有未确认分镜。请先返回分镜页，将每个镜头标记为“已确认”；未全部确认前不能创建批次。")
                                    .arg(dialog.batchShots.length)
                            color: dialog.batchStoryboardConfirmed ? "#8EC8A3" : "#E2BD83"
                            wrapMode: Text.WordWrap
                        }
                        Repeater {
                            objectName: "videoBatchOverrideRepeater"
                            model: dialog.batchShots
                            delegate: ColumnLayout {
                                required property var modelData
                                property string targetShotId: modelData.id
                                objectName: "batchOverrideShot_" + targetShotId
                                Layout.fillWidth: true
                                Label { text: modelData.title; color: "#ECEDEF" }
                                Label {
                                    text: modelData.contentStatus === "confirmed"
                                        ? qsTr("分镜已确认") : qsTr("分镜未确认")
                                    color: modelData.contentStatus === "confirmed"
                                        ? "#8EC8A3" : "#E2BD83"
                                }
                                ComboBox {
                                    objectName: "batchOverride_" + targetShotId + "_visualType"
                                    Layout.fillWidth: true
                                    textRole: "text"
                                    valueRole: "value"
                                    model: [
                                        { text: qsTr("沿用公共视觉类型"), value: "" },
                                        { text: qsTr("实拍感"), value: "live_action" },
                                        { text: qsTr("二维动画"), value: "animation_2d" },
                                        { text: qsTr("三维动画"), value: "animation_3d" },
                                        { text: qsTr("动态漫画"), value: "dynamic_comic" }
                                    ]
                                    currentIndex: {
                                        const saved = (dialog.shotOverrides[targetShotId] || ({}))
                                            .visualType || ""
                                        for (let i = 0; i < model.length; ++i)
                                            if (model[i].value === saved) return i
                                        return 0
                                    }
                                    Accessible.name: qsTr("%1的视觉类型例外")
                                        .arg(modelData.title)
                                    onActivated: dialog.setShotOverride(
                                        targetShotId, "visualType", currentValue)
                                }
                                ComboBox {
                                    objectName: "batchOverride_" + targetShotId + "_continuityIntent"
                                    Layout.fillWidth: true
                                    textRole: "text"
                                    valueRole: "value"
                                    model: [
                                        { text: qsTr("沿用公共连续性意图"), value: "" },
                                        { text: qsTr("沿用已确认设定"), value: "maintain" },
                                        { text: qsTr("有意改变设定"), value: "intentional_change" }
                                    ]
                                    currentIndex: {
                                        const saved = (dialog.shotOverrides[targetShotId] || ({}))
                                            .continuityIntent || ""
                                        for (let i = 0; i < model.length; ++i)
                                            if (model[i].value === saved) return i
                                        return 0
                                    }
                                    Accessible.name: qsTr("%1的连续性意图覆盖")
                                        .arg(modelData.title)
                                    onActivated: dialog.setShotOverride(
                                        targetShotId, "continuityIntent", currentValue)
                                }
                                Repeater {
                                    model: dialog.batchOverrideFields
                                    delegate: TextField {
                                        required property var modelData
                                        objectName: "batchOverride_" + targetShotId + "_" + modelData.key
                                        Layout.fillWidth: true
                                        Accessible.name: qsTr("%1的%2覆盖")
                                            .arg(targetShotId).arg(modelData.label)
                                        placeholderText: qsTr("%1专用要求（留空沿用公共内容）")
                                            .arg(modelData.label)
                                        maximumLength: modelData.key === "continuityChangeNote"
                                            ? 2000 : 8000
                                        onTextEdited: dialog.setShotOverride(targetShotId,
                                                                           modelData.key, text)
                                    }
                                }
                            }
                        }
                        CheckBox {
                            id: storyboardConfirmed
                            objectName: "videoBatchStoryboardConfirmed"
                            text: qsTr("我已检查本场分镜及公共/逐镜头生成条件")
                        }
                    }
                }

                GridLayout {
                    Layout.fillWidth: true
                    enabled: !dialog.taskId
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 8
                    TextField { id: subjectField; objectName: "videoSubject"; Layout.fillWidth: true; Accessible.name: qsTr("主体"); placeholderText: qsTr("主体") }
                    ComboBox {
                        id: continuityIntent
                        objectName: "videoContinuityIntent"
                        Layout.fillWidth: true
                        Accessible.name: qsTr("连续性意图")
                        textRole: "text"
                        valueRole: "value"
                        model: [
                            { text: qsTr("沿用已确认设定"), value: "maintain" },
                            { text: qsTr("有意改变人物状态、服装或环境"), value: "intentional_change" }
                        ]
                    }
                    TextField {
                        id: continuityChangeNoteField
                        objectName: "videoContinuityChangeNote"
                        Layout.fillWidth: true
                        Accessible.name: qsTr("有意变化说明")
                        placeholderText: qsTr("说明有意改变的设定，例如换装或场景变化")
                        maximumLength: 2000
                        visible: continuityIntent.currentValue === "intentional_change"
                    }
                    TextField { id: actionField; objectName: "videoAction"; Layout.fillWidth: true; Accessible.name: qsTr("动作"); placeholderText: qsTr("动作") }
                    TextField { id: expressionField; objectName: "videoExpression"; Layout.fillWidth: true; Accessible.name: qsTr("表情姿态"); placeholderText: qsTr("表情 / 姿态") }
                    TextField { id: environmentField; objectName: "videoEnvironment"; Layout.fillWidth: true; Accessible.name: qsTr("场景环境"); placeholderText: qsTr("场景 / 环境") }
                    TextField { id: framingField; objectName: "videoFraming"; Layout.fillWidth: true; Accessible.name: qsTr("景别构图"); placeholderText: qsTr("景别 / 构图") }
                    TextField { id: cameraAngleField; objectName: "videoCameraAngle"; Layout.fillWidth: true; Accessible.name: qsTr("机位"); placeholderText: qsTr("例如：平视、低机位仰拍、俯拍") }
                    TextField { id: cameraField; objectName: "videoCameraMovement"; Layout.fillWidth: true; Accessible.name: qsTr("镜头运动"); placeholderText: qsTr("镜头运动") }
                    TextField { id: emotionField; objectName: "videoEmotion"; Layout.fillWidth: true; Accessible.name: qsTr("情绪"); placeholderText: qsTr("情绪") }
                    TextField { id: paceField; objectName: "videoPace"; Layout.fillWidth: true; Accessible.name: qsTr("节奏"); placeholderText: qsTr("节奏") }
                    TextField { id: styleField; objectName: "videoStyle"; Layout.fillWidth: true; Accessible.name: qsTr("视觉风格"); placeholderText: qsTr("视觉风格") }
                    TextField { id: preserveField; objectName: "videoPreserveElements"; Layout.fillWidth: true; Accessible.name: qsTr("保留元素"); placeholderText: qsTr("保留的角色 / 服饰 / 道具") }
                    TextField { id: avoidField; objectName: "videoAvoidElements"; Layout.fillWidth: true; Accessible.name: qsTr("避免元素"); placeholderText: qsTr("避免内容") }
                    TextField { id: preferredReferenceField; objectName: "videoPreferredReferenceElements"; Layout.fillWidth: true; Accessible.name: qsTr("优先参考"); placeholderText: qsTr("优先参考的角色、服装、道具、地点、色彩或光线"); maximumLength: 4000 }
                    TextField { id: motionField; objectName: "videoMotionElements"; Layout.fillWidth: true; Accessible.name: qsTr("运动元素"); placeholderText: qsTr("需要运动的元素") }
                    TextField { id: stillField; objectName: "videoStillElements"; Layout.fillWidth: true; Accessible.name: qsTr("静止元素"); placeholderText: qsTr("保持静止的元素") }
                }

                GroupBox {
                    title: qsTr("动态漫画画格序列")
                    Layout.fillWidth: true
                    visible: visualType.currentValue === "dynamic_comic"
                    enabled: !dialog.taskId
                    ColumnLayout {
                        anchors.fill: parent
                        Repeater {
                            objectName: "dynamicComicFrameRepeater"
                            model: dialog.dynamicComicFrames
                            delegate: ColumnLayout {
                                required property var modelData
                                required property int index
                                property int frameIndex: index
                                Layout.fillWidth: true
                                Label {
                                    text: qsTr("画格 %1（顺序即播放顺序）").arg(index + 1)
                                    color: "#ECEDEF"
                                }
                                ComboBox {
                                    objectName: "dynamicComicFrameReference_" + index
                                    Layout.fillWidth: true
                                    textRole: "text"
                                    valueRole: "value"
                                    model: [{ text: qsTr("不关联图片画格"), value: "" }]
                                        .concat(dialog.referenceOptions.filter(
                                            asset => asset.mediaType === "image").map(asset => ({
                                                text: asset.title, value: asset.id
                                            })))
                                    currentIndex: {
                                        const id = modelData.referenceAssetId || ""
                                        for (let choice = 0; choice < model.length; ++choice)
                                            if (model[choice].value === id) return choice
                                        return 0
                                    }
                                    Accessible.name: qsTr("画格 %1 静态图片参考").arg(index + 1)
                                    onActivated: function(choiceIndex) {
                                        const choice = model[choiceIndex]
                                        dialog.setDynamicComicFrameReference(
                                            frameIndex, choice ? choice.value : "")
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.referenceAssetTitle
                                        ? qsTr("本格使用图片：%1").arg(modelData.referenceAssetTitle)
                                        : qsTr("本格尚未关联静态图片")
                                    color: "#A5A8AE"
                                    wrapMode: Text.WordWrap
                                }
                                SpinBox {
                                    id: frameDuration
                                    from: 1
                                    to: 600
                                    editable: true
                                    value: Number(modelData.durationSeconds) || 3
                                    Accessible.name: qsTr("画格 %1 时长秒数").arg(index + 1)
                                    onValueModified: dialog.updateDynamicComicFrame(
                                        index, "durationSeconds", value)
                                }
                                TextField {
                                    Layout.fillWidth: true
                                    text: modelData.motionElements || ""
                                    Accessible.name: qsTr("画格 %1 运动元素").arg(index + 1)
                                    placeholderText: qsTr("本格要运动的画面元素")
                                    onTextEdited: dialog.updateDynamicComicFrame(
                                        index, "motionElements", text)
                                }
                                TextField {
                                    Layout.fillWidth: true
                                    text: modelData.stillElements || ""
                                    Accessible.name: qsTr("画格 %1 静止元素").arg(index + 1)
                                    placeholderText: qsTr("本格保持静止的画面元素")
                                    onTextEdited: dialog.updateDynamicComicFrame(
                                        index, "stillElements", text)
                                }
                                TextField {
                                    Layout.fillWidth: true
                                    text: modelData.dialogue || ""
                                    Accessible.name: qsTr("画格 %1 台词").arg(index + 1)
                                    placeholderText: qsTr("与本格对应的台词或旁白（可留空）")
                                    onTextEdited: dialog.updateDynamicComicFrame(
                                        index, "dialogue", text)
                                }
                                Button {
                                    text: qsTr("移除此画格")
                                    onClicked: dialog.removeDynamicComicFrame(index)
                                }
                            }
                        }
                        Button {
                            objectName: "addDynamicComicFrame"
                            text: qsTr("添加画格")
                            enabled: dialog.dynamicComicFrames.length < 64
                            onClicked: dialog.dynamicComicFrames = dialog.dynamicComicFrames.concat([{
                                durationSeconds: 3, motionElements: "", stillElements: "", dialogue: ""
                            }])
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("逐格检查运动元素、静止元素和台词。这里记录生成意图，不代表已生成的动画内容经过自动视觉核验。")
                            color: "#B8BBC1"
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                GroupBox {
                    title: qsTr("作品上下文")
                    Layout.fillWidth: true
                    enabled: !dialog.taskId
                    ColumnLayout {
                        anchors.fill: parent
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            CheckBox { id: includeBrief; objectName: "videoIncludeBrief"; text: qsTr("作品简报"); checked: false }
                            CheckBox { id: includeScene; objectName: "videoIncludeScene"; text: qsTr("场次信息"); checked: true }
                            CheckBox { id: includeShot; objectName: "videoIncludeShot"; text: qsTr("当前镜头"); checked: true }
                            CheckBox { id: includeScript; objectName: "videoIncludeScript"; text: qsTr("关联剧本") }
                            CheckBox { id: includeBible; objectName: "videoIncludeBible"; text: qsTr("关联创作设定") }
                        }
                        VideoContextSources {
                            Layout.fillWidth: true
                            sources: {
                                dialog.contextRevision
                                return dialog.contextSourceOptions()
                            }
                            excludedSourceIds: dialog.excludedSourceIds
                            onSelectionChanged: (sourceId, included) =>
                                dialog.selectContextSource(sourceId, included)
                        }
                    }
                }

                GroupBox {
                    title: qsTr("已有视觉参考（最多 8 项）")
                    Layout.fillWidth: true
                    enabled: !dialog.taskId
                    ColumnLayout {
                        anchors.fill: parent
                        Repeater {
                            objectName: "videoGenerationReferenceRepeater"
                            model: dialog.referenceOptions
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                CheckBox {
                                    objectName: "videoReference_" + modelData.id
                                    Layout.fillWidth: true
                                    text: qsTr("%1 · %2 · 权利状态：%3%4%5")
                                        .arg(modelData.title).arg(modelData.mediaType)
                                        .arg(modelData.rightsStatus)
                                        .arg(modelData.partialReferenceAspects
                                            && modelData.partialReferenceAspects.length
                                            ? qsTr(" · 仅参考：%1").arg(dialog.referenceScopeSummary(
                                                modelData.partialReferenceAspects)) : "")
                                        .arg(modelData.partialReferenceGuidance
                                            ? qsTr(" · 说明：%1").arg(
                                                modelData.partialReferenceGuidance) : "")
                                    Accessible.name: text
                                    checked: dialog.selectedReferenceIds.indexOf(modelData.id) >= 0
                                    enabled: checked || dialog.selectedReferenceIds.length < 8
                                    onToggled: dialog.toggleReference(modelData.id, checked)
                                }
                                Button {
                                    objectName: "previewVideoReference_" + modelData.id
                                    visible: modelData.mediaType === "image"
                                    enabled: visible
                                    text: qsTr("预览图片")
                                    Accessible.name: qsTr("预览参考图片：%1").arg(modelData.title)
                                    onClicked: dialog.previewReferenceImage(modelData)
                                }
                            }
                        }
                        Label {
                            visible: dialog.referenceOptions.length === 0
                            text: qsTr("没有可用的本地视觉参考；可在生成设置中留空继续。")
                            color: "#A5A8AE"
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    enabled: !dialog.taskId
                    Label { text: qsTr("目标时长（秒；0 为不指定）") }
                    SpinBox { id: duration; objectName: "videoDuration"; from: 0; to: 600; value: 0; editable: true }
                    ComboBox {
                        id: aspectRatio
                        objectName: "videoAspectRatio"
                        model: ["未指定", "9:16", "16:9", "1:1", "4:3", "3:4"]
                        currentIndex: 0
                    property string selectedValue: currentIndex === 0 ? "" : currentText
                    }
                    ComboBox {
                        id: resolution
                        objectName: "videoResolution"
                        model: ["未指定", "720p", "1080p", "2K", "4K"]
                        currentIndex: 0
                    property string selectedValue: currentIndex === 0 ? "" : currentText
                    }
                    Label { text: qsTr("候选数") }
                    SpinBox { id: candidateCount; objectName: "videoCandidateCount"; from: 1; to: 8; value: 1 }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("生成服务的协议、费用、时长限制和取消能力按所选服务实际情况核验。当前配置未填写的数据会明确标为未知。")
                    color: "#E2BD83"
                    wrapMode: Text.WordWrap
                }

                GroupBox {
                    title: qsTr("批量任务进度")
                    Layout.fillWidth: true
                    visible: dialog.batchMode && !!dialog.taskId
                    ColumnLayout {
                        anchors.fill: parent
                        Repeater {
                            model: dialog.batchTaskStates
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("%1 · %2 · 候选 %3%4")
                                        .arg(modelData.title).arg(dialog.taskStatusLabel(modelData.displayStatus))
                                        .arg(modelData.candidates)
                                        .arg(modelData.error ? " · " + modelData.error : "")
                                    color: modelData.status === "failed" ? "#F09A83" : "#ECEDEF"
                                    wrapMode: Text.WordWrap
                                }
                                Button {
                                    visible: modelData.candidates > 0
                                    text: qsTr("审核候选")
                                    onClicked: {
                                        const shot = dialog.projects.shots.find(
                                            item => item.id === modelData.shotId)
                                        if (shot) dialog.reviewShotRequested(shot)
                                    }
                                }
                                Button {
                                    visible: ["failed", "cancelled", "interrupted"].indexOf(
                                                modelData.status) >= 0
                                    text: qsTr("单独重试")
                                    onClicked: {
                                        const retryId = dialog.generationController.prepareRetry(
                                            modelData.id)
                                        if (!retryId) {
                                            dialog.localError = dialog.generationController.errorMessage
                                            return
                                        }
                                        dialog.showPreparedTask(retryId)
                                    }
                                }
                            }
                        }
                    }
                }

                GroupBox {
                    title: qsTr("视频任务记录")
                    Layout.fillWidth: true
                    visible: dialog.showTaskHistory
                    ColumnLayout {
                        anchors.fill: parent
                        Label {
                            Layout.fillWidth: true
                            visible: dialog.taskHistory.length === 0
                            text: qsTr("尚无视频生成任务。")
                            color: "#A5A8AE"
                        }
                        Repeater {
                            model: dialog.taskHistory
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("%1 · %2 · 候选 %3%4")
                                        .arg(modelData.title).arg(dialog.taskStatusLabel(
                                            modelData.status, modelData.targetType))
                                        .arg(modelData.candidates)
                                        .arg(modelData.error ? " · " + modelData.error : "")
                                    color: modelData.status === "failed"
                                        || modelData.status === "interrupted" ? "#F09A83" : "#ECEDEF"
                                    wrapMode: Text.WordWrap
                                }
                                Button {
                                    visible: modelData.targetType === "episode"
                                        && modelData.status !== "cancelled"
                                    text: qsTr("查看批次")
                                    onClicked: dialog.showExistingBatch(modelData.id)
                                }
                                Button {
                                    visible: modelData.targetType === "shot"
                                        && modelData.candidates > 0
                                    text: qsTr("审核候选")
                                    onClicked: {
                                        const shot = dialog.projects.shots.find(
                                            item => item.id === modelData.targetId)
                                        if (shot) dialog.reviewShotRequested(shot)
                                    }
                                }
                                Button {
                                    visible: modelData.targetType === "shot"
                                        && ["failed", "cancelled", "interrupted"].indexOf(
                                            modelData.status) >= 0
                                    text: qsTr("准备重试")
                                    onClicked: {
                                        const retryId = dialog.generationController.prepareRetry(
                                            modelData.id)
                                        if (!retryId) {
                                            dialog.localError = dialog.generationController.errorMessage
                                            return
                                        }
                                        dialog.showPreparedTask(retryId)
                                        dialog.localError = ""
                                    }
                                }
                                Button {
                                    visible: ["awaiting_confirmation", "running"].indexOf(
                                                modelData.status) >= 0
                                    text: qsTr("取消")
                                    onClicked: {
                                        if (!dialog.generationController.cancelTask(modelData.id))
                                            dialog.localError =
                                                dialog.generationController.errorMessage
                                    }
                                }
                            }
                        }
                    }
                }

                GroupBox {
                    title: qsTr("发送前检查与预览")
                    Layout.fillWidth: true
                    visible: Object.keys(dialog.preview).length > 0
                    ColumnLayout {
                        anchors.fill: parent
                        Label {
                            objectName: "videoPreflightSummary"
                            Layout.fillWidth: true
                            text: {
                                const check = dialog.preview.preflight || ({})
                                const unknowns = check.unknowns || []
                                const blockers = check.blockers || []
                                const warnings = check.warnings || []
                                const adjustments = check.adjustments || []
                                const failedTarget = dialog.preview.valid === false
                                    && dialog.preview.targetTitle
                                    ? qsTr("未通过镜头：%1\n").arg(dialog.preview.targetTitle) : ""
                                return failedTarget + qsTr("服务：%1 / %2 · 发送范围：%3\n数据处理说明：%4\n限制来源：%5\n参考：%6 项\n候选数量：%7\n未知：%8\n提示：%9\n阻止提交：%10\n调整建议：%11\n服务限制：%12")
                                    .arg(check.service || "").arg(check.model || "")
                                    .arg(check.networkScope === "local" ? qsTr("本机服务")
                                        : qsTr("外部服务；确认后发送"))
                                    .arg(check.dataHandlingNote || qsTr("未提供"))
                                    .arg(check.constraintsSource || qsTr("未核验"))
                                    .arg(check.referenceCount || 0)
                                    .arg(check.candidateCount || qsTr("未记录"))
                                    .arg(unknowns.join("；") || qsTr("无"))
                                    .arg(warnings.join("；") || qsTr("无"))
                                    .arg(blockers.join("；") || qsTr("无"))
                                    .arg(adjustments.join("；") || qsTr("无"))
                                    .arg((check.constraints || []).join("；") || qsTr("未取得已知限制"))
                            }
                            color: "#E2BD83"
                            wrapMode: Text.WordWrap
                        }
                        TextArea {
                            objectName: "videoRequestPreview"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 120
                            readOnly: true
                            wrapMode: TextEdit.Wrap
                            text: dialog.preview.requestText || ""
                        }
                        Repeater {
                            model: dialog.preview.children || []
                            delegate: ColumnLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Label { text: modelData.title; color: "#ECEDEF" }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("候选数量：%1\n提示：%2\n调整建议：%3")
                                        .arg(modelData.preflight.candidateCount || qsTr("未记录"))
                                        .arg((modelData.preflight.warnings || []).join("；") || qsTr("无"))
                                        .arg((modelData.preflight.adjustments || []).join("；") || qsTr("无"))
                                    color: "#E2BD83"
                                    wrapMode: Text.WordWrap
                                }
                                TextArea {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 140
                                    readOnly: true
                                    wrapMode: TextEdit.Wrap
                                    text: modelData.requestText
                                }
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: {
                                const sourceNames = (dialog.preview.sources || [])
                                    .map(item => item.title).join("、") || qsTr("无文字资料")
                                const referenceNames = (dialog.preview.references || [])
                                    .map(item => item.title || item.id).join("、") || qsTr("无媒体参考")
                                return qsTr("文字来源：%1\n媒体参考：%2\n请按来源核对授权及服务条款。")
                                    .arg(sourceNames).arg(referenceNames)
                            }
                            color: "#B8BBC1"
                            wrapMode: Text.WordWrap
                        }
                        Button {
                            objectName: "toggleVideoSelectedContextDetails"
                            visible: (dialog.preview.sources || []).length > 0
                                || (dialog.preview.children || []).length > 0
                            text: dialog.selectedContextDetailsExpanded
                                ? qsTr("收起本次文字资料") : qsTr("查看本次文字资料内容")
                            onClicked: dialog.selectedContextDetailsExpanded =
                                !dialog.selectedContextDetailsExpanded
                        }
                        TextArea {
                            objectName: "videoSelectedContextDetails"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 220
                            visible: dialog.selectedContextDetailsExpanded
                            readOnly: true
                            wrapMode: TextEdit.Wrap
                            Accessible.name: qsTr("本次实际发送的文字资料内容")
                            text: dialog.selectedContextPreviewText()
                        }
                    }
                }

                Label {
                    objectName: "videoGenerationStatus"
                    id: statusLabel
                    Layout.fillWidth: true
                    text: dialog.localError || dialog.generationController.statusMessage
                    color: dialog.localError ? "#F09A83" : "#B8BBC1"
                    wrapMode: Text.WordWrap
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            Button {
                objectName: "prepareVideoGeneration"
                text: qsTr("生成发送预览")
                enabled: !dialog.taskRunning && !dialog.taskId && !!dialog.selectedProfileId
                    && (!dialog.batchMode || (storyboardConfirmed.checked
                        && dialog.batchStoryboardConfirmed))
                onClicked: dialog.preparePreview()
            }
            Button {
                objectName: "editVideoGenerationInputs"
                text: qsTr("修改要求")
                visible: !!dialog.taskId && !dialog.taskRunning && !dialog.batchMode
                onClicked: dialog.returnToEditing()
            }
            Button {
                text: qsTr("查看任务与候选")
                onClicked: {
                    dialog.showTaskHistory = !dialog.showTaskHistory
                    if (dialog.showTaskHistory) dialog.refreshTaskHistory()
                }
            }
            Button {
                objectName: "retryVideoGeneration"
                text: qsTr("重新尝试")
                visible: !!dialog.taskId && !dialog.taskRunning
                    && ["failed", "cancelled", "interrupted"].indexOf(
                        dialog.projects.aiTask(dialog.taskId).status) >= 0
                onClicked: dialog.prepareRetry()
            }
            Button {
                objectName: "confirmVideoGeneration"
                text: dialog.batchMode ? qsTr("确认批量发送") : qsTr("确认发送")
                visible: !!dialog.taskId
                    && dialog.projects.aiTask(dialog.taskId).status === "awaiting_confirmation"
                enabled: !dialog.taskRunning && dialog.preview.valid === true
                    && dialog.preview.preflight.adapterAvailable === true
                    && dialog.preview.preflight.valid === true
                onClicked: dialog.confirmSend()
            }
            Button {
                objectName: "cancelVideoGeneration"
                text: qsTr("取消任务")
                visible: dialog.taskRunning
                onClicked: {
                    const cancelled = dialog.batchMode
                        ? dialog.generationController.cancelBatch(dialog.taskId)
                        : dialog.generationController.cancelTask(dialog.taskId)
                    if (!cancelled)
                        dialog.localError = dialog.generationController.errorMessage
                    dialog.refreshBatchStatus()
                }
            }
            Button {
                objectName: "cancelVideoBatch"
                text: qsTr("取消未完成镜头")
                visible: dialog.batchMode && !!dialog.taskId && !dialog.taskRunning
                    && dialog.projects.aiTask(dialog.taskId).status === "running"
                onClicked: {
                    if (!dialog.generationController.cancelBatch(dialog.taskId))
                        dialog.localError = dialog.generationController.errorMessage
                    dialog.refreshBatchStatus()
                }
            }
            Button {
                objectName: "closeVideoGenerationDialog"
                text: qsTr("关闭")
                onClicked: dialog.close()
            }
        }
    }

    Dialog {
        id: referenceImagePreviewDialog
        objectName: "videoReferenceImagePreviewDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(720, parent.width - 32)
        height: Math.min(620, parent.height - 32)
        title: dialog.referencePreviewTitle
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("仅显示本机作品中的参考图片；只有在生成发送预览中保留勾选后才会作为请求参考。")
                color: "#B8BBC1"
                wrapMode: Text.WordWrap
            }
            Image {
                id: referenceImagePreview
                objectName: "videoReferenceImagePreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                source: dialog.referencePreviewSource
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                sourceSize.width: 1920
                sourceSize.height: 1920
            }
            Label {
                Layout.fillWidth: true
                visible: referenceImagePreview.status === Image.Error
                text: qsTr("参考图片无法解码或读取。")
                color: "#F09A83"
            }
        }
    }
}
