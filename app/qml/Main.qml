import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "Forge"

ApplicationWindow {
    id: window

    visible: true
    width: 1280
    height: 820
    minimumWidth: 900
    minimumHeight: 620
    title: qsTr("镜造")
    onActiveFocusItemChanged: focusRevealTimer.restart()
    Timer {
        id: focusRevealTimer
        // 重复器新建控件后先完成布局，再根据最终位置滚动。
        interval: 16
        onTriggered: FocusNavigation.reveal(window.activeFocusItem)
    }

    readonly property color panelColor: Theme.panel
    readonly property color raisedColor: Theme.raised
    readonly property color borderColor: Theme.border
    readonly property color primaryText: Theme.text
    readonly property color secondaryText: Theme.secondary
    readonly property color accentColor: Theme.accent
    readonly property var projectControllerReference: projectController
    readonly property var aiGenerationDialog: aiGenerationDialogLoader.item
    property bool compactNavigation: false
    readonly property string activeProjectId: projectController.currentProjectId
    onActiveProjectIdChanged: {
        if (!pageScroll || !pageScroll.contentItem) return
        pageScroll.contentItem.contentY = 0
        workspaceRail.requestedIndex = -1
        showDetails.checked = false
    }
    property var sequenceOriginReturn: ({})
    property string sequenceOriginError: ""
    property int sequenceOriginNavigation: 0
    function originField(item, name) {
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { var found = originField(child, name); if (found) return found }
        return null
    }
    function openSequenceOrigin(target, back) {
        if (target.projectId !== projectController.currentProjectId || target.root !== projectController.currentProjectPath) return
        sequenceOriginReturn = back; sequenceOriginError = ""
        if (target.episodeId && !projectController.selectEpisode(target.episodeId)) { sequenceOriginError = projectController.errorMessage; return }
        var navigation = ++sequenceOriginNavigation
        Qt.callLater(function() {
            if (navigation !== window.sequenceOriginNavigation || target.projectId !== projectController.currentProjectId || target.root !== projectController.currentProjectPath
                    || target.episodeId && target.episodeId !== projectController.currentEpisodeId) return
            var field = null
            if (target.kind === "shot") {
                var shot = projectController.shots.find(function(item) { return item.id === target.id })
                if (shot) { shotDesignDialog.showShot(shot); return }
            } else if (target.kind === "scene") {
                if (projectController.sceneDetailsSnapshot(target.id).scene) { sceneDetailsDialog.showScene(target.id); return }
            } else if (target.kind === "dialogue" || target.kind === "dialogueCandidate") {
                if (dialogueManagerDialog.showOrigin(target.kind === "dialogue" ? target.id : target.parentId,
                    target.kind === "dialogueCandidate" ? target.id : "")) return
            } else if (target.kind === "sound" || target.kind === "soundCandidate") {
                if (soundManagerDialog.showOrigin(target.kind === "sound" ? target.id : target.parentId,
                    target.kind === "soundCandidate" ? target.id : "")) return
            } else if (target.kind === "subtitle") { if (dialogueManagerDialog.showSubtitleOrigin(target.id)) return
            } else if (target.kind === "visual") {
                if (visualAssetsDialog.showImageOrigin(target.id, target.parentId)) return
            } else if (target.kind === "bible") {
                for (var b = 0; b < bibleItemRepeater.count; ++b) {
                    var bible = bibleItemRepeater.itemAt(b)
                    if (bible.bibleItem.id === target.id) { field = originField(bible, "bibleOriginLabel"); break }
                }
            } else if (target.kind === "script") {
                if (!target.versionId && projectController.scriptTextEditable) field = scriptTextField
                else if (!target.versionId) {
                    for (var i = 0; i < scriptBlockRepeater.count; ++i) {
                        var block = scriptBlockRepeater.itemAt(i)
                        if (block.modelData.id === target.id) { field = originField(block, "scriptBlockEditor_" + target.id); break }
                    }
                } else for (var v = 0; v < scriptVersionsRepeater.count; ++v) {
                    var version = scriptVersionsRepeater.itemAt(v)
                    if (version.versionInfo.id === target.versionId) { field = originField(version, "scriptVersionBlock_" + target.id); break }
                }
            }
            if (field && field.visible) {
                field.forceActiveFocus(Qt.OtherFocusReason)
                if (typeof field.cursorPosition === "number") field.cursorPosition = 0
                FocusNavigation.reveal(field)
            }
            else window.sequenceOriginError = qsTr("来源当前不可定位，请返回剪辑重新读取关联。")
        })
    }
    function returnToSequenceOrigin() {
        ++sequenceOriginNavigation
        var back = sequenceOriginReturn
        if (back.projectId !== projectController.currentProjectId || back.root !== projectController.currentProjectPath) { sequenceOriginReturn = ({}); return }
        if (!projectController.selectEpisode(back.episodeId)) { sequenceOriginError = projectController.errorMessage; return }
        if (!projectController.editSequenceSnapshot(back.versionId).sequence) { sequenceOriginError = qsTr("原剪辑版本已不存在。"); return }
        sequenceOriginReturn = ({}); sequenceOriginError = ""; sequenceManagerDialog.showOrigins(back.versionId, back.contentId)
    }
    Connections {
        target: projectController
        function onEpisodeChanged() { ++window.sequenceOriginNavigation }
        function onProjectChanged() {
            if (window.sequenceOriginReturn.projectId !== projectController.currentProjectId
                    || window.sequenceOriginReturn.root !== projectController.currentProjectPath) {
                window.sequenceOriginReturn = ({}); window.sequenceOriginError = ""
                ++window.sequenceOriginNavigation
            }
        }
    }
    function openImpactScene(episodeId, sceneId) {
        if (!projectController.selectEpisode(episodeId)) return
        const snapshot = projectController.sceneDetailsSnapshot(sceneId)
        if (!snapshot.scene) return
        sceneDetailsDialog.showScene(sceneId)
    }
    function openSceneReview(episodeId, impactId) {
        if (!projectController.selectEpisode(episodeId)) return
        sceneReviewDialog.showImpact(impactId)
    }
    function openQualityShot(finding) {
        const episodeId = finding.episodeId
        const shotId = finding.shotId
        const sceneMissing = finding.code === "shot_scene_missing"
        if (!projectController.selectEpisode(episodeId)) return
        Qt.callLater(function() {
            if (projectController.currentEpisodeId !== episodeId) return
            const shot = projectController.shots.find(item => item.id === shotId)
            if (!shot) return
            if (!sceneMissing) {
                shotDesignDialog.showShot(shot)
                return
            }
            for (let i = 0; i < shotsRepeater.count; ++i) {
                const card = shotsRepeater.itemAt(i)
                if (card.shotInfo.id !== shotId) continue
                const field = card.sceneSelector
                const viewport = pageScroll.contentItem
                const point = field.mapToItem(viewport.contentItem, 0, 0)
                viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height, point.y - 40))
                field.forceActiveFocus(Qt.OtherFocusReason)
                return
            }
        })
    }
    readonly property var qualityProjectEstimate: projectController.qualityReport.projectEstimate || ({})
    property bool ideaMode: true
    property bool templateMode: false
    property bool briefQuestionsExpanded: true
    Connections {
        target: projectController
        function onCurrentProjectIdChanged() {
            window.briefQuestionsExpanded = true
        }
    }
    property string newProjectType: "single_short"
    property string pendingEpisodeRemovalId: ""
    property string pendingSceneRemovalId: ""
    property string pendingBibleItemId: ""
    property string pendingBibleItemName: ""
    property string newBibleItemType: "character"
    property string newScriptBlockType: "scene_heading"
    property string newScriptSceneId: ""
    property string scriptVersionLanguage: "English"
    property string scriptVersionType: "translation"
    property string scriptVersionSourceId: ""
    property string scriptVersionCompareSourceId: ""
    property string newShotSceneId: ""
    property string newVisualReferenceSceneId: ""
    property string pendingScriptVersionRestoreId: ""
    property string scriptVersionComparison: ""
    property alias projectStoryFieldsView: projectStoryFieldsRepeater
    property alias briefQuestionsView: briefQuestionRepeater
    property alias scenesView: scenesRepeater
    property alias scriptBlocksView: scriptBlockRepeater
    property alias shotsView: shotsRepeater
    property alias visualReferencesView: visualReferencesRepeater
    property alias scriptVersionsView: scriptVersionsRepeater
    readonly property var bibleTypes: [
        { key: "project_position", label: qsTr("作品定位") },
        { key: "story_rule", label: qsTr("故事规则") },
        { key: "era", label: qsTr("时代") },
        { key: "character", label: qsTr("角色") },
        { key: "location", label: qsTr("地点") },
        { key: "relationship", label: qsTr("人物关系") },
        { key: "prop", label: qsTr("道具") },
        { key: "visual_tone", label: qsTr("视觉基调") },
        { key: "continuity_fact", label: qsTr("连续性事实") },
        { key: "localization_term", label: qsTr("本地化词条") }
    ]
    readonly property var bibleCertaintyStatuses: [
        { key: "confirmed", label: qsTr("确定") },
        { key: "provisional", label: qsTr("暂定") },
        { key: "undecided", label: qsTr("待决定") },
        { key: "immutable", label: qsTr("禁止改变") }
    ]
    readonly property var storyDevelopmentFields: [
        { key: "theme", label: qsTr("主题"), hint: qsTr("故事希望表达的核心问题或情感是什么？") },
        { key: "storySynopsis", label: qsTr("故事梗概"), hint: qsTr("用几句话说明故事从开始到结局的主要发展。") },
        { key: "centralConflict", label: qsTr("核心冲突"), hint: qsTr("主角想达成什么，主要阻力是什么？") },
        { key: "characterRelationships", label: qsTr("人物关系"), hint: qsTr("记录关键人物之间的关系和变化。") },
        { key: "endingDirection", label: qsTr("结局方向"), hint: qsTr("描述希望抵达的结局，不必现在定稿。") },
        { key: "episodeOutline", label: qsTr("分集大纲"), hint: qsTr("多集作品可按集记录主要事件；单集作品可留空。") },
        { key: "sceneOutline", label: qsTr("场次大纲"), hint: qsTr("按顺序写下每场的目的、冲突或转折。") }
    ]
    function briefClarificationQuestions() {
        const story = projectController.currentProjectStory || ({})
        const questions = [
            { key: "centralConflict", prompt: qsTr("主角最想要什么，主要阻碍是什么？") },
            { key: "theme", prompt: qsTr("希望观众看完后留下什么感受或思考？") },
            { key: "storySynopsis", prompt: qsTr("除了这句话，故事接下来可能发生什么？") },
            { key: "endingDirection", prompt: qsTr("你希望故事最终走向怎样的结局？") },
            { key: "characterRelationships", prompt: qsTr("哪些人物关系会推动故事，关系将如何变化？") }
        ]
        return questions.filter(function(question) {
            return !String(story[question.key] || "").trim()
        }).slice(0, 3)
    }
    function focusProjectStoryField(key) {
        for (let index = 0; index < projectStoryFieldsRepeater.count; ++index) {
            const row = projectStoryFieldsRepeater.itemAt(index)
            if (row && row.modelData.key === key) {
                row.editor.forceActiveFocus(Qt.TabFocusReason)
                return
            }
        }
    }
    readonly property var scriptBlockTypes: [
        { key: "unstructured_text", label: qsTr("自由文本") },
        { key: "scene_heading", label: qsTr("场景标题") },
        { key: "scene_description", label: qsTr("场景描述") },
        { key: "action", label: qsTr("动作") },
        { key: "character", label: qsTr("角色") },
        { key: "dialogue", label: qsTr("对白") },
        { key: "parenthetical", label: qsTr("括号提示") },
        { key: "narration", label: qsTr("旁白") },
        { key: "voice_over", label: qsTr("画外音") },
        { key: "sound_effect", label: qsTr("音效") },
        { key: "music", label: qsTr("音乐") },
        { key: "transition", label: qsTr("转场") }
    ]
    readonly property var contentStatuses: [
        { key: "draft", label: qsTr("草稿") },
        { key: "confirmed", label: qsTr("已确认") },
        { key: "suggestion", label: qsTr("建议，待确认") }
    ]
    readonly property var scriptVersionTypes: [
        { key: "original", label: qsTr("原稿") },
        { key: "translation", label: qsTr("译稿") },
        { key: "generated_candidate", label: qsTr("生成候选") },
        { key: "user_edit", label: qsTr("用户编辑稿") },
        { key: "confirmed", label: qsTr("已确认稿") },
        { key: "archived", label: qsTr("归档稿") }
    ]
    readonly property var scriptVersionStatuses: [
        { key: "draft", label: qsTr("草稿") },
        { key: "candidate", label: qsTr("候选") },
        { key: "confirmed", label: qsTr("已确认") },
        { key: "archived", label: qsTr("归档，只读") }
    ]
    readonly property var visualReferenceUsages: [
        { key: "character_appearance", label: qsTr("角色外观") },
        { key: "location", label: qsTr("地点") },
        { key: "composition", label: qsTr("构图") },
        { key: "costume", label: qsTr("服装") },
        { key: "prop", label: qsTr("道具") },
        { key: "emotion", label: qsTr("情绪") },
        { key: "lighting", label: qsTr("光线") },
        { key: "color", label: qsTr("色彩") },
        { key: "style", label: qsTr("风格") }
    ]

    readonly property var scriptSceneOptions: {
        const options = [{ id: "", title: qsTr("未关联场次") }]
        for (const scene of projectController.scenes) {
            options.push({ id: scene.id, title: qsTr("场次 %1 · %2")
                          .arg(scene.sortOrder + 1).arg(scene.title || qsTr("待命名")) })
        }
        return options
    }

    readonly property var scriptVersionSourceOptions: {
        const options = [{ id: "", title: qsTr("当前剧本") }]
        for (const version of projectController.scriptVersions) {
            options.push({ id: version.id,
                          title: version.language + " · "
                                 + window.scriptVersionTypeLabel(version.versionType) })
        }
        return options
    }

    readonly property var storyboardSceneOptions: {
        const options = []
        for (const scene of projectController.scenes) {
            options.push({ id: scene.id,
                          title: qsTr("场次 %1 · %2")
                                 .arg(scene.sortOrder + 1)
                                 .arg(scene.title || qsTr("待命名")) })
        }
        return options
    }

    function bibleTypeLabel(type) {
        const item = bibleTypes.find(entry => entry.key === type)
        return item ? item.label : type
    }

    function bibleDetailFields(type) {
        const fields = {
            project_position: [
                { key: "corePromise", label: qsTr("核心承诺") },
                { key: "intendedAudience", label: qsTr("目标受众") },
                { key: "appeal", label: qsTr("主要看点") },
                { key: "overallTone", label: qsTr("整体基调") }
            ],
            story_rule: [
                { key: "rule", label: qsTr("规则") },
                { key: "consequence", label: qsTr("违反后果") },
                { key: "exceptions", label: qsTr("例外") }
            ],
            era: [
                { key: "timePeriod", label: qsTr("时间范围") },
                { key: "socialContext", label: qsTr("社会背景") },
                { key: "technologyLevel", label: qsTr("技术水平") }
            ],
            character: [
                { key: "identity", label: qsTr("身份") },
                { key: "goal", label: qsTr("目标") },
                { key: "motivation", label: qsTr("动机") },
                { key: "conflict", label: qsTr("冲突") },
                { key: "experience", label: qsTr("经历") },
                { key: "personality", label: qsTr("性格") },
                { key: "speechStyle", label: qsTr("说话方式") },
                { key: "appearance", label: qsTr("外观") },
                { key: "costume", label: qsTr("常用服装") },
                { key: "hairstyle", label: qsTr("发型") },
                { key: "ageAppearance", label: qsTr("年龄感") },
                { key: "bodyType", label: qsTr("体态") },
                { key: "signatureFeatures", label: qsTr("标志特征") },
                { key: "relationships", label: qsTr("关系") },
                { key: "growth", label: qsTr("成长变化") }
            ],
            location: [
                { key: "function", label: qsTr("地点功能") },
                { key: "timeConditions", label: qsTr("时间条件") },
                { key: "visualFeatures", label: qsTr("视觉特征") },
                { key: "availableProps", label: qsTr("可用道具") },
                { key: "limitations", label: qsTr("限制") }
            ],
            relationship: [
                { key: "parties", label: qsTr("关系双方") },
                { key: "relationshipType", label: qsTr("关系类型") },
                { key: "history", label: qsTr("关系经历") },
                { key: "tension", label: qsTr("关系冲突") },
                { key: "change", label: qsTr("变化") }
            ],
            prop: [
                { key: "function", label: qsTr("道具功能") },
                { key: "appearance", label: qsTr("外观") },
                { key: "owner", label: qsTr("持有人") },
                { key: "constraints", label: qsTr("使用限制") }
            ],
            visual_tone: [
                { key: "palette", label: qsTr("色彩") },
                { key: "style", label: qsTr("视觉风格") },
                { key: "lighting", label: qsTr("光线") },
                { key: "camera", label: qsTr("镜头感") },
                { key: "references", label: qsTr("风格说明") }
            ],
            continuity_fact: [
                { key: "fact", label: qsTr("事实") },
                { key: "scope", label: qsTr("适用范围") },
                { key: "verification", label: qsTr("校验方式") },
                { key: "relatedItems", label: qsTr("关联设定") }
            ],
            localization_term: [
                { key: "sourceLanguage", label: qsTr("原文语言") },
                { key: "targetLanguage", label: qsTr("目标语言") },
                { key: "translatedTerm", label: qsTr("建议译名") },
                { key: "tone", label: qsTr("语气／用法") },
                { key: "usageNotes", label: qsTr("语境备注") }
            ]
        }
        return fields[type] || []
    }

    function bibleCertaintyStatusIndex(status) {
        return Math.max(0, bibleCertaintyStatuses.findIndex(entry => entry.key === status))
    }

    function storyDevelopmentFieldIndex(key) {
        return Math.max(0, storyDevelopmentFields.findIndex(entry => entry.key === key))
    }

    function scriptBlockTypeLabel(type) {
        const item = scriptBlockTypes.find(entry => entry.key === type)
        return item ? item.label : type
    }

    function scriptBlockTypeIndex(type) {
        return Math.max(0, scriptBlockTypes.findIndex(entry => entry.key === type))
    }

    function contentStatusIndex(status) {
        return Math.max(0, contentStatuses.findIndex(entry => entry.key === status))
    }

    function scriptSceneIndex(sceneId) {
        return Math.max(0, scriptSceneOptions.findIndex(entry => entry.id === sceneId))
    }

    function sceneLabel(sceneId) {
        if (!sceneId)
            return qsTr("未关联场次")
        const scene = projectController.scenes.find(entry => entry.id === sceneId)
        return scene ? qsTr("场次 %1 · %2").arg(scene.sortOrder + 1).arg(scene.title)
                     : qsTr("场次已移除")
    }

    function scriptVersionTypeLabel(type) {
        const item = scriptVersionTypes.find(entry => entry.key === type)
        return item ? item.label : type
    }

    function scriptVersionTypeIndex(type) {
        return Math.max(0, scriptVersionTypes.findIndex(entry => entry.key === type))
    }

    function scriptVersionStatusIndex(status) {
        return Math.max(0, scriptVersionStatuses.findIndex(entry => entry.key === status))
    }

    function visualReferenceUsageLabel(usage) {
        const item = visualReferenceUsages.find(entry => entry.key === usage)
        return item ? item.label : usage
    }

    function visualReferenceUsageIndex(usage) {
        return Math.max(0, visualReferenceUsages.findIndex(entry => entry.key === usage))
    }

    function formatFileSize(byteCount) {
        if (byteCount < 1024)
            return qsTr("%1 B").arg(byteCount)
        if (byteCount < 1024 * 1024)
            return qsTr("%1 KB").arg((byteCount / 1024).toFixed(1))
        if (byteCount < 1024 * 1024 * 1024)
            return qsTr("%1 MB").arg((byteCount / 1048576).toFixed(1))
        return qsTr("%1 GB").arg((byteCount / 1073741824).toFixed(2))
    }

    function scriptVersionSourceIndex(versionId) {
        return Math.max(0, scriptVersionSourceOptions.findIndex(entry => entry.id === versionId))
    }

    function openAiGenerationDialog() {
        aiGenerationDialogLoader.active = true
        aiGenerationDialogLoader.item.open()
    }

    onClosing: function(close) {
        if (projectController.aiGenerationBusy) {
            close.accepted = false
            pendingAiRequestsDialog.open()
            return
        }
        mediaTemporaryCleanupController.cancel()
        if (projectController.audioIoBusy) {
            close.accepted = false
            if (sequencePreviewController.busy) { sequencePreviewController.cancel() }
            else if (sequenceSourceController.busy) { sequenceSourceController.cancel(); sequenceManagerDialog.open() }
            else if (sequenceFormatInspector.busy) { sequenceFormatInspector.cancel(); sequenceManagerDialog.open() }
            else if (mediaCapabilityController.busy) { mediaCapabilityController.cancel(); sequenceManagerDialog.open() }
            else if (videoProxyController.busy) { videoProxyController.cancel(); sequenceManagerDialog.open() }
            else if (audioSignalCheckController.busy) { audioSignalCheckController.cancel() }
            else if (soundMixPreviewController.busy) { soundMixPreviewController.cancel(); soundManagerDialog.open() }
            else if (dialoguePreviewController.busy) { dialoguePreviewController.cancel(); dialogueManagerDialog.open() }
            else if (dialogueMediaBatchController.busy) { dialogueMediaBatchController.cancel(); dialogueManagerDialog.open() }
            else if (dialogueMediaCheckController.busy) { dialogueMediaCheckController.cancel(); dialogueManagerDialog.open() }
            else if (speechBatchController.busy) { speechBatchController.cancel(); dialogueManagerDialog.open() }
            else if (speechGenerationController.busy) { speechGenerationController.cancel(); dialogueManagerDialog.open() }
            else if (soundAudioController.busy) { soundAudioController.cancel(); soundManagerDialog.showManager() }
            else { dialogueAudioController.cancel(); dialogueManagerDialog.open() }
            return
        }
        speechBatchController.discard()
        speechGenerationController.discard()
        dialogueAudioController.cancel()
        soundAudioController.cancel()
        if (projectController.projectDuplicateBusy) {
            close.accepted = false
            projectController.cancelProjectDuplicate()
            duplicateProjectDialog.open()
            return
        }
        if (projectController.projectRemovalBusy) {
            close.accepted = false
            projectController.cancelProjectRemovalTask()
            removeProjectDialog.open()
            return
        }
        if (projectController.packageRestorePreviewBusy) {
            close.accepted = false
            projectController.cancelPackageRestorePreview()
            packageSourceDialog.open()
            return
        }
        if (projectController.removalPreviewBusy) {
            close.accepted = false
            projectController.cancelRemovalPreview()
            removeProjectDialog.open()
            return
        }
        if (projectController.removalBackupBusy) {
            close.accepted = false
            projectController.cancelRemovalBackup()
            removeProjectDialog.open()
            return
        }
        if (projectController.packagePreviewBusy) {
            close.accepted = false
            projectController.cancelProjectPackagePreview()
            packageContentsDialog.open()
            return
        }
        if (projectController.packageCreateBusy) {
            close.accepted = false
            projectController.cancelProjectPackage()
            packageContentsDialog.open()
            return
        }
        if (projectController.packageRestoreBusy) {
            close.accepted = false
            projectController.cancelPackageRestore()
            packageSourceDialog.open()
            return
        }
        if (mediaTemporaryCleanupController.busy) {
            close.accepted = false; mediaTemporaryCleanupDialog.open(); return
        }
        if (!documentImportController.flushDraft()) {
            close.accepted = false
            scriptImportDialog.open()
        }
        if (projectController.hasOpenProject
                && projectController.saveStatus !== "saved") {
            close.accepted = false
            projectController.retrySave()
        }
    }

    MessageDialog {
        id: pendingAiRequestsDialog
        objectName: "pendingAiRequestsDialog"
        title: qsTr("AI 生成仍在进行")
        text: qsTr("请等待生成完成，或在对应的文本、图片或视频任务中取消后，再退出应用。")
        buttons: MessageDialog.Ok
    }

    FolderDialog {
        id: libraryFolderDialog
        title: qsTr("选择作品资料库目录")
        onAccepted: {
            if (projectController.setLibraryRootUrl(selectedFolder)) {
                libraryPathField.text = projectController.libraryRoot
            }
        }
    }

    ProjectPackageDialog {
        id: packageContentsDialog
        projects: projectController
    }

    ImportSourceRecoveryDialog {
        id: importSourceRecoveryDialog
        projects: projectController
    }

    Connections {
        target: projectController
        function onLibraryChanged() { libraryPathField.text = projectController.libraryRoot }
    }

    ProjectPackageRestoreDialog {
        id: packageSourceDialog
        projects: projectController
    }

    ProjectRemovalDialog {
        id: removeProjectDialog
        projects: projectController
    }

    ProjectDuplicateDialog {
        id: duplicateProjectDialog
        projects: projectController
    }

    QualityIntentionalDialog {
        id: qualityIntentionalDialog
        projects: projectController
    }

    VoiceProfileDialog {
        id: voiceProfileDialog
        projects: projectController
    }
    SoundManagerDialog { id: soundManagerDialog; projects: projectController; audio: soundAudioController; mixPreview: soundMixPreviewController }
    SequenceManagerDialog { id: sequenceManagerDialog; projects: projectController; sources: sequenceSourceController; preview: sequencePreviewController; inspector: sequenceFormatInspector; capabilities: mediaCapabilityController; proxies: videoProxyController; exporter: sequenceExportController; extraction: mediaExtractionController; processor: mediaProcessingController
        onOriginRequested: function(target, back) { window.openSequenceOrigin(target, back) } }
    VoiceAuthorizationDialog { id: voiceAuthorizationDialog; projects: projectController }
    TrustRightsDialog { id: trustRightsDialog; projects: projectController
        onLocateContent: function(target) {
            if (target.episodeId && !projectController.selectEpisode(target.episodeId)) return
            var parts = target.key.split(":"), kind = parts.shift(), id = parts.join(":")
            if (kind === "sequence") sequenceManagerDialog.showTrustLocation(id, target.firstFrame || 0)
            else if (kind === "shot") {
                var shot = projectController.shots.find(item => item.id === id)
                if (shot) shotDesignDialog.showShot(shot)
            }
            else if (kind === "dialogue") dialogueManagerDialog.showOrigin(id, "")
            else if (kind === "subtitle") dialogueManagerDialog.showSubtitleOrigin(id)
            else trustRightsDialog.showManager(target.key)
        }
    }
    PrivacyRecordsDialog { id: privacyRecordsDialog; projects: projectController }
    TrustRiskDialog { id: trustRiskDialog; projects: projectController; onInspectAsset: key => trustRightsDialog.showManager(key) }
    DialogueManagerDialog {
        id: dialogueManagerDialog
        projects: projectController
        audio: dialogueAudioController
        previewController: dialoguePreviewController
    }
    SceneDetailsDialog {
        id: sceneDetailsDialog
        projects: projectController
    }

    StoryStructureDialog {
        id: storyStructureDialog
        parent: Overlay.overlay
        controller: projectController
    }
    SceneExtractionDialog { id: sceneExtractionDialog; controller: projectController }
    VisualAssetsDialog {
        id: visualAssetsDialog
        controller: projectController
        imageGenerationController: aiImageGenerationController
        settingsController: aiSettingsController
        onRequestSettings: aiServiceSettingsDialog.open()
    }
    SceneReviewDialog {
        id: sceneReviewDialog
        projects: projectController
        onEditSceneRequested: sceneId => Qt.callLater(function() { sceneDetailsDialog.showScene(sceneId) })
    }

    ShotDesignDialog {
        id: shotDesignDialog
        projects: projectController
    }

    VideoCandidateReviewDialog {
        id: videoCandidateReviewDialog
        projects: projectController
        onRedraftRequested: (shot, sourceTaskId) =>
            videoGenerationDialog.showShotFromTask(shot, sourceTaskId)
    }

    VideoGenerationDialog {
        id: videoGenerationDialog
        projects: projectController
        generationController: aiVideoGenerationController
        settingsController: aiSettingsController
        onRequestSettings: aiServiceSettingsDialog.open()
        onReviewShotRequested: shot => videoCandidateReviewDialog.showShot(shot)
    }

    Dialog {
        id: removeEpisodeDialog
        title: qsTr("移除剧集")
        modal: true
        width: Math.min(520, window.width - 40)
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: projectController.removeEpisode(window.pendingEpisodeRemovalId)
        contentItem: Text {
            text: qsTr("移除后，该集及其内容将从当前作品结构中删除。确定继续吗？")
            color: primaryText
            wrapMode: Text.WordWrap
            padding: 18
        }
    }

    Dialog {
        id: removeSceneDialog
        title: qsTr("移除场次")
        modal: true
        width: Math.min(520, window.width - 40)
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: projectController.removeScene(window.pendingSceneRemovalId)
        contentItem: Text {
            text: qsTr("此场次会从当前剧集结构中移除。确定继续吗？")
            color: primaryText
            wrapMode: Text.WordWrap
            padding: 18
        }
    }

    Dialog {
        id: removeBibleItemDialog
        title: qsTr("删除全剧角色或地点")
        modal: true
        width: Math.min(520, window.width - 40)
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: projectController.removeBibleItem(window.pendingBibleItemId)
        contentItem: Text {
            text: qsTr("删除“%1”会解除它在所有剧集中的引用。确定继续吗？")
                  .arg(window.pendingBibleItemName)
            color: window.primaryText
            wrapMode: Text.WordWrap
            padding: 18
        }
    }

    Dialog {
        id: historyDialog
        objectName: "historyDialog"
        title: qsTr("保存的内容快照")
        modal: true
        width: Math.min(700, window.width - 40)
        standardButtons: Dialog.Close
        property string snapshotText: ""
        contentItem: TextArea {
            readOnly: true
            wrapMode: TextEdit.Wrap
            text: historyDialog.snapshotText
            color: primaryText
            selectByMouse: true
            implicitWidth: 640
            implicitHeight: 420
        }
    }

    Dialog {
        id: versionComparisonDialog
        objectName: "versionComparisonDialog"
        title: qsTr("剧本版本差异")
        modal: true
        width: Math.min(820, window.width - 40)
        standardButtons: Dialog.Close
        contentItem: TextArea {
            readOnly: true
            wrapMode: TextEdit.NoWrap
            text: window.scriptVersionComparison
            color: primaryText
            selectByMouse: true
            implicitWidth: 760
            implicitHeight: 480
            font.family: "Consolas"
        }
    }

    Dialog {
        id: restoreScriptVersionDialog
        objectName: "restoreScriptVersionDialog"
        title: qsTr("恢复剧本版本")
        modal: true
        width: Math.min(820, window.width - 40)
        standardButtons: Dialog.Yes | Dialog.Cancel
        onAccepted: {
            if (projectController.restoreScriptVersion(
                        window.pendingScriptVersionRestoreId)) {
                window.pendingScriptVersionRestoreId = ""
            }
        }
        contentItem: ColumnLayout {
            spacing: 10
            Text {
                Layout.fillWidth: true
                text: qsTr("影响范围：当前剧集的剧本段落和该集语言字段。其他剧集、场次结构与创作圣经不变。确认后，当前剧本会先保存为独立版本；恢复后的段落会作为草稿。")
                color: primaryText
                wrapMode: Text.WordWrap
            }
            TextArea {
                Accessible.name: qsTr("版本差异，减号表示删除，加号表示新增")
                Keys.priority: Keys.BeforeItem
                Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                Layout.fillWidth: true
                Layout.preferredHeight: 420
                readOnly: true
                wrapMode: TextEdit.NoWrap
                text: window.scriptVersionComparison
                color: primaryText
                selectByMouse: true
                font.family: "Consolas"
            }
        }
    }

    WorkspaceRail {
        id: workspaceRail
        objectName: "workspaceRail"
        visible: projectController.hasOpenProject
        compact: window.width < 1140 || window.compactNavigation
        width: implicitWidth
        height: pageScroll.height
        y: pageScroll.y
        viewport: pageScroll.contentItem
        sections: [
            { group: qsTr("作品"), key: "overview", label: qsTr("作品概览"), icon: "overview", target: workspacePanel },
            { key: "episodes", label: qsTr("剧集结构"), icon: "episodes", target: episodeListPanel },
            { group: qsTr("创作"), key: "bible", label: qsTr("创作圣经"), icon: "book", target: biblePanel },
            { key: "episode", label: qsTr("单集简报"), icon: "brief", target: episodeBriefPanel },
            { key: "brief", label: qsTr("作品简报"), icon: "brief", target: briefPanel },
            { key: "scene", label: qsTr("场次信息"), icon: "scene", target: scenePanel },
            { key: "script", label: qsTr("剧本正文"), icon: "script", target: scriptPanel },
            { key: "storyboard", label: qsTr("分镜与参考"), icon: "shots", target: storyboardPanel },
            { key: "versions", label: qsTr("版本与语言"), icon: "versions", target: scriptVersionsPanel },
            { group: qsTr("制作"), key: "dialogue", label: qsTr("对白与字幕"), icon: "voice" },
            { key: "sound", label: qsTr("音乐与音效"), icon: "audio" },
            { key: "sequence", label: qsTr("剪辑与导出"), icon: "cut" },
            { group: qsTr("管理"), key: "quality", label: qsTr("作品检查"), icon: "check", target: qualityPanel },
            { key: "impact", label: qsTr("变化影响"), icon: "link", target: storyImpactPanel },
            { key: "history", label: qsTr("修改历史"), icon: "history", target: projectHistoryPanel }
        ]
        onLaunch: action => {
            if (action === "dialogue") dialogueManagerDialog.open()
            else if (action === "sound") soundManagerDialog.showManager()
            else if (action === "sequence") sequenceManagerDialog.showManager()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: window.height < 650 ? 50 : 58
            color: Theme.chrome
            Rectangle { width: parent.width; height: 1; anchors.bottom: parent.bottom; color: Theme.border }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: window.width < 1140 ? 6 : 10

                Image {
                    source: "icons/mark.svg"
                    sourceSize.width: 32; sourceSize.height: 32
                }
                Text {
                    text: qsTr("镜造")
                    color: primaryText
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 22
                    color: borderColor
                }

                Button {
                    objectName: "toggleWorkspaceRail"
                    visible: projectController.hasOpenProject && window.width >= 1140
                    flat: true
                    horizontalPadding: 6
                    Layout.preferredWidth: 34
                    icon.source: "icons/collapse.svg"
                    display: AbstractButton.IconOnly
                    text: window.compactNavigation ? qsTr("展开导航") : qsTr("收起导航")
                    Accessible.name: text
                    ToolTip.text: text
                    ToolTip.visible: hovered || visualFocus
                    onClicked: window.compactNavigation = !window.compactNavigation
                }

                Text {
                    textFormat: Text.PlainText
                    text: projectController.hasOpenProject
                          ? projectController.currentProjectName
                          : qsTr("作品资料库")
                    color: secondaryText
                    font.pixelSize: 14
                    elide: Text.ElideRight
                    Layout.minimumWidth: 24
                    Layout.fillWidth: true
                }

                Button {
                    icon.source: window.width < 1100 ? "" : "icons/settings.svg"
                    flat: true
                    objectName: "openAiServiceSettingsButton"
                    text: qsTr("AI 服务")
                    onClicked: aiServiceSettingsDialog.open()
                }
                Button {
                    icon.source: window.width < 1100 ? "" : "icons/tools.svg"
                    flat: true
                    objectName: "openMaintenanceMenu"; text: qsTr("工具"); Accessible.name: qsTr("工具与维护")
                    onClicked: maintenanceMenu.popup()
                    Menu {
                        id: maintenanceMenu
                        MenuItem { objectName: "openTrustRights"; text: qsTr("来源与权利…"); enabled: projectController.hasOpenProject; onTriggered: trustRightsDialog.showManager() }
                        MenuItem { objectName: "openPrivacyRecords"; text: qsTr("外部服务发送记录…"); enabled: projectController.hasOpenProject; onTriggered: privacyRecordsDialog.showManager() }
                        MenuItem { objectName: "openTrustRisk"; text: qsTr("内容风险规则与检查…"); enabled: projectController.hasOpenProject; onTriggered: trustRiskDialog.showManager() }
                        MenuItem { objectName: "openMediaTemporaryCleanup"; text: qsTr("临时媒体清理…"); onTriggered: mediaTemporaryCleanupDialog.open() }
                    }
                }
                Button {
                    objectName: "openImportDraftsButton"
                    text: qsTr("导入草稿")
                    visible: documentImportController.savedDrafts.length > 0
                    onClicked: importDraftsDialog.open()
                }

                Button {
                    icon.source: "icons/spark.svg"
                    objectName: "openAiGenerationButton"
                    text: qsTr("AI 创作")
                    visible: projectController.hasOpenProject
                    primaryAction: true
                    onClicked: window.openAiGenerationDialog()
                }

                Rectangle {
                    visible: projectController.hasOpenProject
                    radius: 6
                    color: projectController.saveStatus === "failed"
                           ? "#572F31"
                           : projectController.saveStatus === "unsaved"
                             ? "#57452A"
                             : projectController.saveStatus === "saving"
                               ? "#35414A"
                               : "#303C35"
                    implicitWidth: saveStatusText.implicitWidth + 22
                    implicitHeight: 30

                    Text {
                        id: saveStatusText
                    objectName: "saveStatusIndicator"
                        anchors.centerIn: parent
                        text: projectController.saveStatusLabel
                        color: projectController.saveStatus === "failed" ? Theme.error
                               : projectController.saveStatus === "saved" ? Theme.success : primaryText
                        font.pixelSize: 12
                    }
                }

                Button {
                    visible: projectController.hasOpenProject
                             && projectController.saveStatus === "failed"
                    objectName: "retrySaveButton"
                    text: qsTr("重试保存")
                    primaryAction: true
                    onClicked: projectController.retrySave()
                }

                Button {
                    visible: projectController.hasOpenProject
                    icon.source: window.width < 1100 ? "" : "icons/export.svg"
                    flat: true
                    objectName: "createProjectPackageButton"
                    text: qsTr("导出资料包")
                    onClicked: packageContentsDialog.open()
                }

                Button {
                    visible: projectController.hasOpenProject
                    icon.source: window.width < 1100 ? "" : "icons/return.svg"
                    flat: true
                    objectName: "closeProjectButton"
                    text: qsTr("关闭作品")
                    onClicked: projectController.closeProject()
                }
            }
        }

        Rectangle {
            visible: projectController.errorMessage.length > 0
            Layout.fillWidth: true
            implicitHeight: errorTopText.implicitHeight + 22
            color: "#3D3030"

            Text {
                id: errorTopText
                objectName: "errorMessageText"
                anchors.fill: parent
                anchors.leftMargin: 28
                anchors.rightMargin: 28
                anchors.topMargin: 11
                anchors.bottomMargin: 11
                text: projectController.errorMessage
                color: Theme.error
                font.pixelSize: 13
                wrapMode: Text.WordWrap
            }
        }

        Rectangle {
            visible: projectController.operationMessage.length > 0
            Layout.fillWidth: true
            implicitHeight: operationMessageText.implicitHeight + 22
            color: "#303C35"

            Text {
                id: operationMessageText
                objectName: "operationMessageText"
                anchors.fill: parent
                anchors.leftMargin: 28
                anchors.rightMargin: 28
                anchors.topMargin: 11
                anchors.bottomMargin: 11
                text: projectController.operationMessage
                color: primaryText
                font.pixelSize: 13
                wrapMode: Text.WordWrap
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.leftMargin: 28; Layout.rightMargin: 28
            visible: Boolean(window.sequenceOriginReturn.versionId)
            Button { objectName: "returnToSequenceOrigin"; text: qsTr("返回剪辑来源"); enabled: !projectController.audioIoBusy
                onClicked: window.returnToSequenceOrigin() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: window.sequenceOriginError ? Theme.error : secondaryText
                text: window.sequenceOriginError || qsTr("正在查看剪辑关联的来源。关闭来源窗口后，可返回原剪辑版本。") }
        }
        ScrollView {
            id: pageScroll
            rightPadding: 0
            objectName: "projectPageScroll"
            Layout.leftMargin: workspaceRail.visible ? workspaceRail.width : 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            contentHeight: pageContent.implicitHeight + 16

            ColumnLayout {
                id: pageContent
                onImplicitHeightChanged: focusRevealTimer.restart()
                width: Math.min(pageScroll.availableWidth - (window.width < 1140 ? 36 : 56),
                                projectController.hasOpenProject ? 1176 : 1080)
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 16

                Item { Layout.preferredHeight: 4 }

                Item {
                    visible: !projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: Math.round(width * 156 / 1080)
                    Image {
                        anchors.fill: parent
                        source: "icons/dusk.svg"
                        sourceSize.width: 1620; sourceSize.height: 234
                    }
                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: 28
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Text {
                            text: qsTr("从一个故事开始")
                            color: Theme.text
                            font.pixelSize: window.width < 1050 ? 26 : 30
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1
                        }
                        Text {
                            text: qsTr("把一句灵感写成剧本，再把每一场故事变成镜头。")
                            color: Theme.secondary
                            font.pixelSize: 14
                        }
                    }
                }

                Rectangle {
                    visible: !projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: libraryContent.implicitHeight + 36
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: libraryContent
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true

                            Rectangle {
                                Layout.preferredWidth: 32
                                Layout.preferredHeight: 32
                                radius: 6
                                color: Theme.selected
                                Text {
                                    anchors.centerIn: parent
                                    text: "01"
                                    color: accentColor
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: qsTr("作品资料库")
                                color: primaryText
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                                leftPadding: 4
                            }

                            Text {
                                text: qsTr("仅保存在本机")
                                color: secondaryText
                                font.pixelSize: 12
                                rightPadding: 6
                            }

                            Button {
                                icon.source: "icons/history.svg"
                                flat: true
                                objectName: "restoreProjectPackageButton"
                                text: qsTr("恢复资料包")
                                onClicked: packageSourceDialog.open()
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("请选择本机 NTFS 固定磁盘上的文件夹。暂不支持网络盘、同步目录或移动磁盘。")
                            color: secondaryText
                            font.pixelSize: 13
                            wrapMode: Text.WordWrap
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            TextField {
                                Accessible.name: qsTr("作品资料库目录")
                                id: libraryPathField
                                Layout.fillWidth: true
                                Layout.minimumHeight: 38
                                text: projectController.libraryRoot
                                placeholderText: qsTr("选择本地文件夹，例如 D:/SceneForgeProjects")
                                selectByMouse: true
                                onAccepted: projectController.setLibraryRoot(text)
                            }

                            Button {
                                icon.source: "icons/folder.svg"
                                text: qsTr("浏览…")
                                onClicked: libraryFolderDialog.open()
                            }

                            Button {
                                text: qsTr("使用此目录")
                                highlighted: projectController.libraryRoot.length === 0 || libraryPathField.text !== projectController.libraryRoot
                                onClicked: projectController.setLibraryRoot(libraryPathField.text)
                            }
                        }

                    }
                }

                Rectangle {
                    visible: !projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: createContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: createContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 14

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Rectangle {
                                Layout.preferredWidth: 32
                                Layout.preferredHeight: 32
                                radius: 6
                                color: Theme.selected
                                Text {
                                    anchors.centerIn: parent
                                    text: "02"
                                    color: accentColor
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3
                                Text {
                                    text: qsTr("新建作品")
                                    color: primaryText
                                    font.pixelSize: 16
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    text: qsTr("任选一种起点，创建后仍可继续调整。")
                                    color: secondaryText
                                    font.pixelSize: 12
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            ButtonGroup { id: entryTypes }
                            ButtonGroup { id: projectTypes }
                            Button {
                                icon.source: "icons/spark.svg"
                                text: qsTr("一句创意")
                                objectName: "ideaEntryButton"
                                checkable: true
                                ButtonGroup.group: entryTypes
                                checked: window.ideaMode
                                onClicked: {
                                    window.ideaMode = true
                                    window.templateMode = false
                                }
                            }

                            Button {
                                text: qsTr("空白作品")
                                objectName: "blankEntryButton"
                                checkable: true
                                ButtonGroup.group: entryTypes
                                checked: !window.ideaMode && !window.templateMode
                                onClicked: {
                                    window.ideaMode = false
                                    window.templateMode = false
                                }
                            }

                            Button {
                                text: qsTr("基础结构模板")
                                checkable: true
                                ButtonGroup.group: entryTypes
                                checked: window.templateMode
                                onClicked: {
                                    window.ideaMode = false
                                    window.templateMode = true
                                }
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: qsTr("作品类型")
                                color: secondaryText
                                font.pixelSize: 13
                                rightPadding: 4
                            }

                            Button {
                                text: qsTr("单集短片")
                                checkable: true
                                ButtonGroup.group: projectTypes
                                checked: window.newProjectType === "single_short"
                                onClicked: window.newProjectType = "single_short"
                            }

                            Button {
                                text: qsTr("多集短剧")
                                checkable: true
                                ButtonGroup.group: projectTypes
                                checked: window.newProjectType === "series"
                                onClicked: window.newProjectType = "series"
                            }
                        }

                        Label {
                            visible: window.templateMode
                            Layout.fillWidth: true
                            color: Theme.secondary
                            text: qsTr("模板只提供可编辑的结构建议，示例内容不会被标为已确认。")
                            wrapMode: Text.Wrap
                        }

                        TextArea {
                            Accessible.name: qsTr("最初的故事想法")
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            id: initialIdeaField
                            objectName: "initialIdeaField"
                            visible: window.ideaMode
                            Layout.fillWidth: true
                            Layout.preferredHeight: 98
                            Layout.minimumHeight: 88
                            font.pixelSize: 15
                            placeholderText: qsTr("写下一个画面、一句对白，或你想讲的故事…")
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            TextField {
                                Accessible.name: qsTr("新作品名称")
                                id: projectNameField
                                objectName: "projectNameField"
                                Layout.fillWidth: true
                                Layout.minimumHeight: 38
                                placeholderText: qsTr("作品名称（可留空）")
                                selectByMouse: true
                                onAccepted: {
                                    if (projectController.createProject(
                                                text,
                                                window.ideaMode ? initialIdeaField.text : "",
                                                window.newProjectType,
                                                window.templateMode ? "basic_structure" : "")) {
                                        text = ""
                                        initialIdeaField.text = ""
                                    }
                                }
                            }

                            Button {
                                icon.source: "icons/plus.svg"
                                objectName: "createProjectButton"
                                text: qsTr("创建作品")
                                primaryAction: true
                                enabled: projectController.libraryRoot.length > 0
                                onClicked: {
                                    if (projectController.createProject(
                                                projectNameField.text,
                                                window.ideaMode ? initialIdeaField.text : "",
                                                window.newProjectType,
                                                window.templateMode ? "basic_structure" : "")) {
                                        projectNameField.text = ""
                                        initialIdeaField.text = ""
                                    }
                                }
                            }
                            Button {
                                icon.source: "icons/import.svg"
                                objectName: "createProjectFromDocument"
                                text: qsTr("从文档新建")
                                enabled: projectController.libraryRoot.length > 0
                                onClicked: scriptImportFileDialog.open()
                            }
                        }
                    }
                }

                Rectangle {
                    visible: !projectController.hasOpenProject
                             && projectController.projects.length > 0
                    objectName: "projectListPanel"
                    Layout.fillWidth: true
                    implicitHeight: projectListContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: projectListContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true

                            Text {
                                text: qsTr("作品列表 · %1").arg(projectController.projects.length)
                                color: primaryText
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                                Layout.fillWidth: true
                            }

                            Button {
                                text: qsTr("刷新")
                                onClicked: projectController.refreshProjects()
                            }

                        }

                        Repeater {
                            objectName: "projectListRepeater"
                            model: projectController.projects

                            delegate: Rectangle {
                                required property var modelData
                                objectName: "projectRow_" + modelData.id
                                Layout.fillWidth: true
                                Layout.preferredHeight: 82
                                radius: 7
                                color: raisedColor

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 12
                                    spacing: 12

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 3

                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.name
                                            font.weight: Font.DemiBold
                                            color: primaryText
                                            font.pixelSize: 14
                                            elide: Text.ElideRight
                                        }

                                        Text {
                                            visible: modelData.archived
                                            text: qsTr("已归档 · 仍可恢复")
                                            color: accentColor
                                            font.pixelSize: 12
                                        }

                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.path
                                            color: secondaryText
                                            font.pixelSize: 12
                                            elide: Text.ElideMiddle
                                        }
                                    }

                                    Button {
                                        primaryAction: true
                                        objectName: "openProjectButton"
                                        Accessible.name: qsTr("打开作品：%1").arg(modelData.name)
                                        text: qsTr("打开")
                                        onClicked: projectController.openProject(modelData.path)
                                    }
                                    Button {
                                        objectName: "duplicateProjectButton"
                                        Accessible.name: qsTr("复制作品：%1").arg(modelData.name)
                                        text: qsTr("复制")
                                        enabled: !projectController.projectDuplicateBusy
                                        onClicked: duplicateProjectDialog.showProject(modelData.path)
                                    }
                                    Button {
                                        objectName: "archiveProjectButton"
                                        Accessible.name: (modelData.archived ? qsTr("取消归档作品：") : qsTr("归档作品：")) + modelData.name
                                        text: modelData.archived ? qsTr("取消归档") : qsTr("归档")
                                        onClicked: projectController.setProjectArchived(modelData.path,
                                                                                       !modelData.archived)
                                    }
                                    Button {
                                        flat: true
                                        objectName: "removeProjectButton"
                                        Accessible.name: qsTr("移到回收站：%1").arg(modelData.name)
                                        text: qsTr("移到回收站…")
                                        onClicked: {
                                            removeProjectDialog.showProject(modelData.path)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    visible: !projectController.hasOpenProject
                             && projectController.libraryIssues.length > 0
                    Layout.fillWidth: true
                    implicitHeight: issueContent.implicitHeight + 28
                    radius: 8
                    color: "#3D3030"
                    border.color: "#745151"

                    ColumnLayout {
                        id: issueContent
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 6

                        Text {
                            text: qsTr("有目录未能识别为作品")
                            color: Theme.error
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }

                        Text {
                            Layout.fillWidth: true
                            text: projectController.libraryIssues.join("\n")
                            color: "#D3B7B5"
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                Rectangle {
                    visible: !projectController.hasOpenProject
                             && projectController.libraryRoot.length > 0
                             && projectController.projects.length === 0
                             && projectController.libraryIssues.length === 0
                    Layout.fillWidth: true
                    implicitHeight: 66
                    radius: 8
                    color: "transparent"
                    border.color: borderColor

                    Text {
                        anchors.centerIn: parent
                        text: qsTr("这里还没有作品。创建一个作品后，它会显示在这里。")
                        color: secondaryText
                        font.pixelSize: 13
                    }
                }

                Rectangle {
                    id: workspacePanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: workspaceContent.implicitHeight + 48
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: workspaceContent
                        anchors.fill: parent
                        anchors.margins: 24
                        spacing: 14

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: projectController.currentProjectName
                                font.pixelSize: 23
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                            Label {
                                text: projectController.currentProjectContentStatus === "confirmed"
                                      ? qsTr("已确认") : qsTr("草稿，待确认")
                                color: projectController.currentProjectContentStatus === "confirmed"
                                       ? Theme.success : Theme.warning
                            }
                            Button {
                                text: projectController.currentProjectContentStatus === "confirmed"
                                      ? qsTr("改回草稿") : qsTr("标记全剧内容已确认")
                                onClicked: projectController.setProjectContentConfirmed(
                                               projectController.currentProjectContentStatus !== "confirmed")
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Label {
                                text: projectController.currentProjectType === "single_short"
                                      ? qsTr("单集短片") : qsTr("多集短剧")
                                color: Theme.accent
                            }
                            Label {
                                text: projectController.currentEpisodeTitle
                                elide: Text.ElideRight
                                Layout.maximumWidth: 180
                                Layout.minimumWidth: 48
                            }
                            Label {
                                text: qsTr("%1 场  ·  %2 个镜头  ·  %3 个剪辑版本")
                                      .arg(projectController.scenes.length).arg(projectController.shots.length)
                                      .arg(projectController.editSequences.length)
                                color: Theme.secondary
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("最近保存  ") + projectController.lastSavedAt
                                horizontalAlignment: Text.AlignRight
                                color: Theme.muted
                                elide: Text.ElideRight
                                font.pixelSize: 12
                            }
                        }
                        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.border }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Label { text: qsTr("作品名称"); color: Theme.secondary }
                            TextField {
                                Accessible.name: qsTr("当前作品名称")
                                id: currentProjectNameEditor
                                objectName: "currentProjectNameEditor"
                                Layout.fillWidth: true
                                Layout.maximumWidth: 520
                                text: projectController.currentProjectName
                                placeholderText: qsTr("作品名称")
                                selectByMouse: true
                                onAccepted: {
                                    if (!projectController.renameProject(text))
                                        text = projectController.currentProjectName
                                }
                            }
                            Button {
                                objectName: "renameProjectButton"
                                text: qsTr("保存名称")
                                onClicked: {
                                    if (!projectController.renameProject(
                                                currentProjectNameEditor.text)) {
                                        currentProjectNameEditor.text =
                                                projectController.currentProjectName
                                    }
                                }
                            }
                            Item { Layout.fillWidth: true }
                            Button {
                                id: showDetails
                                text: checked ? qsTr("收起存储信息") : qsTr("存储信息")
                                flat: true
                                checkable: true
                                icon.source: "icons/folder.svg"
                            }
                        }
                        Label {
                            visible: showDetails.checked
                            Layout.fillWidth: true
                            text: qsTr("作品 ID：%1\n作品位置：%2").arg(projectController.currentProjectId)
                                  .arg(projectController.currentProjectPath)
                            textFormat: Text.PlainText
                            color: Theme.secondary
                            wrapMode: Text.WrapAnywhere
                            font.pixelSize: 12
                        }
                    }
                }

                Rectangle {
                    id: episodeListPanel
                    visible: projectController.hasOpenProject
                             && projectController.currentProjectType === "series"
                    Layout.fillWidth: true
                    implicitHeight: episodeListContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: episodeListContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: qsTr("剧集结构")
                                color: primaryText
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                Layout.fillWidth: true
                            }
                            Button {
                                text: qsTr("新增一集")
                                onClicked: projectController.createEpisode("")
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("作品简报描述全剧方向；每集可以分别维护目标和剧本。集列表顺序可调整。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Repeater {
                            model: projectController.episodes
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 54
                                radius: 6
                                color: modelData.selected ? "#3A3832" : raisedColor
                                border.color: modelData.selected ? accentColor : borderColor

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 8
                                    spacing: 8

                                    Button {
                                        text: modelData.title
                                        highlighted: modelData.selected
                                        onClicked: projectController.selectEpisode(modelData.id)
                                    }

                                    TextField {
                                        Accessible.name: qsTr("剧集名称：%1").arg(modelData.title)
                                        Layout.fillWidth: true
                                        text: modelData.title
                                        placeholderText: qsTr("剧集名称")
                                        selectByMouse: true
                                        onEditingFinished: projectController.renameEpisode(
                                                               modelData.id, text)
                                    }

                                    Text {
                                        text: (modelData.contentStatus === "suggestion"
                                               ? qsTr("结构建议 · ")
                                               : modelData.contentStatus === "confirmed"
                                                 ? qsTr("已确认 · ") : qsTr("草稿 · "))
                                              + modelData.sceneCount + qsTr(" 场")
                                        color: secondaryText
                                        font.pixelSize: 12
                                    }

                                    Button {
                                        Accessible.name: qsTr("上移当前项")
                                        text: "↑"
                                        onClicked: projectController.moveEpisode(modelData.id, -1)
                                    }
                                    Button {
                                        Accessible.name: qsTr("下移当前项")
                                        text: "↓"
                                        onClicked: projectController.moveEpisode(modelData.id, 1)
                                    }
                                    Button {
                                        text: qsTr("复制")
                                        onClicked: projectController.duplicateEpisode(modelData.id)
                                    }
                                    Button {
                                        text: qsTr("拆合…")
                                        onClicked: { projectController.selectEpisode(modelData.id); episodeStructureMenu.popup() }
                                        Menu {
                                            id: episodeStructureMenu
                                            MenuItem { text: qsTr("按场次拆成两集…"); onTriggered: storyStructureDialog.showOperation("split_episode", modelData.id) }
                                            MenuItem { text: qsTr("合并下一集…"); onTriggered: storyStructureDialog.showOperation("merge_episode", modelData.id) }
                                        }
                                    }
                                    Button {
                                        text: qsTr("移除")
                                        onClicked: {
                                            window.pendingEpisodeRemovalId = modelData.id
                                            removeEpisodeDialog.open()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    id: biblePanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: bibleContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: bibleContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10

                        Text {
                            text: qsTr("创作圣经")
                            color: primaryText
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("集中维护作品定位、世界规则、角色、地点、连续性事实和跨集本地化词条。设定可关联到多集，并记录状态、参考资料及修改历史。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            ComboBox {
                                Accessible.name: qsTr("新增设定类型")
                                id: bibleTypeCombo
                                objectName: "bibleTypeCombo"
                                model: window.bibleTypes
                                textRole: "label"
                                currentIndex: Math.max(0, window.bibleTypes.findIndex(
                                                        item => item.key === window.newBibleItemType))
                                onActivated: window.newBibleItemType = window.bibleTypes[currentIndex].key
                            }

                            TextField {
                                Accessible.name: qsTr("新增设定名称")
                                id: bibleItemNameField
                                objectName: "bibleItemNameField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("设定名称")
                                selectByMouse: true
                            }

                            TextField {
                                Accessible.name: qsTr("新增设定简介")
                                id: bibleItemDescriptionField
                                Layout.fillWidth: true
                                placeholderText: qsTr("简要描述（可留空）")
                                selectByMouse: true
                            }

                            Button {
                                objectName: "createBibleItemButton"
                                text: qsTr("添加")
                                primaryAction: true
                                onClicked: {
                                    if (projectController.createBibleItem(
                                                window.newBibleItemType,
                                                bibleItemNameField.text,
                                                bibleItemDescriptionField.text)) {
                                        bibleItemNameField.text = ""
                                        bibleItemDescriptionField.text = ""
                                    }
                                }
                            }
                        }

                        Repeater {
                            id: bibleItemRepeater; objectName: "bibleItemRepeater"
                            model: projectController.bibleItems
                            delegate: Rectangle {
                                objectName: "bibleItemDelegate"
                                required property var modelData
                                property var bibleItem: modelData
                                Layout.fillWidth: true
                                implicitHeight: bibleItemContent.implicitHeight + 20
                                radius: 7
                                color: raisedColor

                                ColumnLayout {
                                    id: bibleItemContent
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            objectName: "bibleOriginLabel"
                                            Accessible.name: window.bibleTypeLabel(bibleItem.itemType) + " · " + bibleItem.name
                                            text: window.bibleTypeLabel(bibleItem.itemType)
                                            color: accentColor
                                            font.pixelSize: 12
                                        }
                                        TextField {
                                            Accessible.name: qsTr("设定名称：%1").arg(bibleItem.name)
                                            Layout.fillWidth: true
                                            text: bibleItem.name
                                            placeholderText: qsTr("名称")
                                            selectByMouse: true
                                            enabled: bibleItem.certaintyStatus !== "immutable"
                                            onEditingFinished: projectController.updateBibleItem(
                                                                   bibleItem.id, text,
                                                                   bibleItem.description)
                                        }
                                        ComboBox {
                                            Accessible.name: qsTr("%1的确定性状态").arg(bibleItem.name)
                                            objectName: "bibleCertaintyStatusCombo"
                                            model: window.bibleCertaintyStatuses
                                            textRole: "label"
                                            currentIndex: window.bibleCertaintyStatusIndex(
                                                              bibleItem.certaintyStatus)
                                            onActivated: projectController.setBibleItemCertaintyStatus(
                                                             bibleItem.id,
                                                             window.bibleCertaintyStatuses[currentIndex].key)
                                        }
                                        Button {
                                            objectName: "bibleItemHistoryButton"
                                            text: qsTr("历史")
                                            onClicked: {
                                                const history = projectController.bibleItemHistory(bibleItem.id)
                                                historyDialog.snapshotText = JSON.stringify(history, null, 2)
                                                historyDialog.open()
                                            }
                                        }
                                        Button {
                                            text: qsTr("删除")
                                            enabled: bibleItem.certaintyStatus !== "immutable"
                                            onClicked: {
                                                window.pendingBibleItemId = bibleItem.id
                                                window.pendingBibleItemName = bibleItem.name
                                                removeBibleItemDialog.open()
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        TextField {
                                            Accessible.name: qsTr("%1的简介").arg(bibleItem.name)
                                            Layout.fillWidth: true
                                            text: bibleItem.description
                                            placeholderText: qsTr("简介")
                                            selectByMouse: true
                                            enabled: bibleItem.certaintyStatus !== "immutable"
                                            onEditingFinished: projectController.updateBibleItem(
                                                                   bibleItem.id, bibleItem.name,
                                                                   text)
                                        }
                                        CheckBox {
                                            text: qsTr("用于本集：") + projectController.currentEpisodeTitle
                                            checked: bibleItem.referenced
                                            onClicked: projectController.setEpisodeBibleReference(
                                                           bibleItem.id, checked)
                                        }
                                    }

                                    Button {
                                        objectName: "editVoiceProfile_" + bibleItem.id
                                        visible: bibleItem.itemType === "character"
                                        text: qsTr("角色声音设定")
                                        Accessible.name: qsTr("%1的角色声音设定").arg(bibleItem.name)
                                        onClicked: voiceProfileDialog.showCharacter(bibleItem.id)
                                    }

                                    Repeater {
                                        objectName: "bibleDetailFieldRepeater"
                                        model: window.bibleDetailFields(bibleItem.itemType)
                                        delegate: RowLayout {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            Text {
                                                Layout.preferredWidth: 100
                                                text: modelData.label
                                                color: secondaryText
                                                font.pixelSize: 12
                                            }
                                            TextField {
                                                Accessible.name: bibleItem.name + " · " + modelData.label
                                                objectName: "bibleDetail_" + modelData.key
                                                Layout.fillWidth: true
                                                text: bibleItem.details[modelData.key] || ""
                                                selectByMouse: true
                                                enabled: bibleItem.certaintyStatus !== "immutable"
                                                onEditingFinished: projectController.updateBibleItemDetail(
                                                                       bibleItem.id,
                                                                       modelData.key,
                                                                       text)
                                            }
                                        }
                                    }

                                    Repeater {
                                        model: bibleItem.references
                                        delegate: RowLayout {
                                            required property var modelData
                                            required property int index
                                            Layout.fillWidth: true
                                            Text {
                                                Layout.fillWidth: true
                                                text: modelData.source + " — " + modelData.purpose
                                                color: secondaryText
                                                font.pixelSize: 12
                                                elide: Text.ElideRight
                                            }
                                            Button {
                                                text: qsTr("移除资料")
                                                enabled: bibleItem.certaintyStatus !== "immutable"
                                                onClicked: projectController.removeBibleItemReference(
                                                               bibleItem.id, index)
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        TextField {
                                            Accessible.name: qsTr("%1的参考来源").arg(bibleItem.name)
                                            id: referenceSourceField
                                            objectName: "bibleReferenceSourceField"
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("参考资料路径或来源")
                                            selectByMouse: true
                                            enabled: bibleItem.certaintyStatus !== "immutable"
                                        }
                                        TextField {
                                            Accessible.name: qsTr("%1的参考用途").arg(bibleItem.name)
                                            id: referencePurposeField
                                            objectName: "bibleReferencePurposeField"
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("参考用途，例如外观、年代考据")
                                            selectByMouse: true
                                            enabled: bibleItem.certaintyStatus !== "immutable"
                                        }
                                        Button {
                                            objectName: "addBibleReferenceButton"
                                            text: qsTr("添加资料")
                                            enabled: bibleItem.certaintyStatus !== "immutable"
                                            onClicked: {
                                                if (projectController.addBibleItemReference(
                                                            bibleItem.id,
                                                            referenceSourceField.text,
                                                            referencePurposeField.text)) {
                                                    referenceSourceField.text = ""
                                                    referencePurposeField.text = ""
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: projectController.bibleItems.length === 0
                            text: qsTr("创作圣经还没有条目。可以先添加角色、地点、规则或其它设定；信息暂不完整也可以留空并标记待决定。")
                            color: secondaryText
                            font.pixelSize: 12
                        }
                    }
                }

                Rectangle {
                    id: episodeBriefPanel
                    visible: projectController.hasOpenProject
                             && projectController.currentProjectType === "series"
                    Layout.fillWidth: true
                    implicitHeight: episodeBriefContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: episodeBriefContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10

                        Text {
                            text: qsTr("单集创作简报 · ") + projectController.currentEpisodeTitle
                            color: primaryText
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }

                        Text {
                            text: qsTr("单集状态：")
                                  + (projectController.currentEpisodeContentStatus === "confirmed"
                                     ? qsTr("已确认")
                                     : projectController.currentEpisodeContentStatus === "suggestion"
                                       ? qsTr("模板建议，待采纳") : qsTr("草稿，待确认"))
                            color: secondaryText
                            font.pixelSize: 12
                        }

                        Button {
                            visible: projectController.currentEpisodeContentStatus === "suggestion"
                            text: qsTr("将结构建议作为草稿开始编辑")
                            onClicked: projectController.acceptEpisodeSuggestions()
                        }

                        Button {
                            visible: projectController.currentEpisodeContentStatus !== "suggestion"
                            text: projectController.currentEpisodeContentStatus === "confirmed"
                                  ? qsTr("改回单集草稿") : qsTr("标记本集内容已确认")
                            onClicked: projectController.setEpisodeContentConfirmed(
                                           projectController.currentEpisodeContentStatus !== "confirmed")
                        }

                        TextArea {
                            Accessible.name: qsTr("本集创意简报")
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            Layout.fillWidth: true
                            Layout.preferredHeight: 80
                            text: projectController.currentEpisodeBrief.description || ""
                            placeholderText: qsTr("本集想讲什么？可暂时留空。")
                            wrapMode: TextEdit.Wrap
                            onTextChanged: if (activeFocus)
                                               projectController.updateEpisodeField("description", text)
                        }

                        Repeater {
                            model: window.storyDevelopmentFields
                            delegate: ColumnLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.label
                                    color: secondaryText
                                    font.pixelSize: 12
                                }
                                TextArea {
                                    Accessible.name: qsTr("本集故事：") + modelData.label
                                    Keys.priority: Keys.BeforeItem
                                    Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                    Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                    objectName: "episodeStoryField_" + modelData.key
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 72
                                    text: projectController.currentEpisodeBrief[modelData.key] || ""
                                    placeholderText: modelData.hint
                                    wrapMode: TextEdit.Wrap
                                    selectByMouse: true
                                    onTextChanged: if (activeFocus)
                                                       projectController.updateEpisodeField(
                                                           modelData.key, text)
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 14
                            rowSpacing: 8

                            Repeater {
                                model: [
                                    {label: qsTr("题材"), key: "genre"},
                                    {label: qsTr("主题"), key: "theme"},
                                    {label: qsTr("目标受众"), key: "targetAudience"},
                                    {label: qsTr("情绪基调"), key: "tone"},
                                    {label: qsTr("目标时长"), key: "targetDuration"},
                                    {label: qsTr("语言"), key: "language"},
                                    {label: qsTr("发布方向"), key: "platformDirection"}
                                ]
                                delegate: ColumnLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Text {
                                        text: modelData.label
                                        color: secondaryText
                                        font.pixelSize: 12
                                    }
                                    TextField {
                                        Accessible.name: qsTr("本集：") + modelData.label
                                        Layout.fillWidth: true
                                        text: projectController.currentEpisodeBrief[modelData.key] || ""
                                        placeholderText: qsTr("待决定")
                                        selectByMouse: true
                                        onTextEdited: projectController.updateEpisodeField(
                                                          modelData.key, text)
                                    }
                                }
                            }
                        }

                        TextArea {
                            Accessible.name: qsTr("本集必须包含的元素")
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            Layout.fillWidth: true
                            Layout.preferredHeight: 60
                            text: projectController.currentEpisodeBrief.requiredElements || ""
                            placeholderText: qsTr("本集必须包含；可留空")
                            wrapMode: TextEdit.Wrap
                            onTextChanged: if (activeFocus)
                                               projectController.updateEpisodeField("requiredElements", text)
                        }

                        TextArea {
                            Accessible.name: qsTr("本集禁止包含的元素")
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            Layout.fillWidth: true
                            Layout.preferredHeight: 60
                            text: projectController.currentEpisodeBrief.forbiddenElements || ""
                            placeholderText: qsTr("本集不要包含；可留空")
                            wrapMode: TextEdit.Wrap
                            onTextChanged: if (activeFocus)
                                               projectController.updateEpisodeField("forbiddenElements", text)
                        }
                    }
                }

                Rectangle {
                    id: briefPanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: briefContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: briefContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 12

                        Text {
                            text: projectController.currentProjectType === "series"
                                  ? qsTr("全剧创作简报") : qsTr("创作简报")
                            color: primaryText
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }

                        Text {
                            Layout.fillWidth: true
                            objectName: "undecidedFieldsHint"
                            text: qsTr("自由创意和结构化信息可以同时填写。空白字段表示“待决定”，可跳过，之后再补充。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Rectangle {
                            objectName: "briefQuestionsPanel"
                            visible: projectController.hasOpenProject
                                     && window.briefClarificationQuestions().length > 0
                            Layout.fillWidth: true
                            implicitHeight: briefQuestionsContent.implicitHeight + 20
                            radius: 6
                            color: raisedColor
                            border.color: borderColor

                            ColumnLayout {
                                id: briefQuestionsContent
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 6
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        Layout.fillWidth: true
                                        text: qsTr("可选的创作问题")
                                        color: primaryText
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                    }
                                    Button {
                                        objectName: "briefQuestionsToggle"
                                        text: window.briefQuestionsExpanded ? qsTr("暂时跳过") : qsTr("查看问题")
                                        Accessible.name: text
                                        onClicked: window.briefQuestionsExpanded = !window.briefQuestionsExpanded
                                    }
                                }
                                Text {
                                    visible: window.briefQuestionsExpanded
                                    Layout.fillWidth: true
                                    text: qsTr("根据尚未填写的故事要点提供，点击问题可跳到对应字段作答；也可以跳过，随时再补充。")
                                    color: secondaryText
                                    font.pixelSize: 12
                                    wrapMode: Text.WordWrap
                                }
                                ColumnLayout {
                                    objectName: "briefQuestionsContent"
                                    visible: window.briefQuestionsExpanded
                                    Layout.fillWidth: true
                                    spacing: 4
                                    Repeater {
                                        id: briefQuestionRepeater
                                        model: window.briefClarificationQuestions()
                                        delegate: Button {
                                            required property var modelData
                                            objectName: "briefQuestion_" + modelData.key
                                            Layout.fillWidth: true
                                            text: modelData.prompt
                                            Accessible.name: qsTr("跳转到对应创作字段并回答：") + modelData.prompt
                                            onClicked: window.focusProjectStoryField(modelData.key)
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            text: qsTr("故事想法")
                            color: primaryText
                            font.pixelSize: 13
                        }

                        TextArea {
                            Accessible.name: qsTr("全剧创意简报")
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            id: briefDescriptionField
                            objectName: "briefDescriptionField"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 120
                            text: projectController.briefDescription
                            placeholderText: qsTr("描述你想讲的故事，也可以暂时留空。")
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            onTextChanged: {
                                if (activeFocus) {
                                    projectController.updateDraftField("description", text)
                                }
                            }
                        }

                        Repeater {
                            id: projectStoryFieldsRepeater
                            objectName: "projectStoryFieldsRepeater"
                            model: window.storyDevelopmentFields
                            delegate: ColumnLayout {
                                required property var modelData
                                property alias editor: projectStoryFieldEditor
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.label
                                    color: secondaryText
                                    font.pixelSize: 12
                                }
                                TextArea {
                                    id: projectStoryFieldEditor
                                    Accessible.name: qsTr("全剧故事：") + modelData.label
                                    Keys.priority: Keys.BeforeItem
                                    Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                    Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                    objectName: "projectStoryField_" + modelData.key
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: modelData.key === "episodeOutline"
                                                            || modelData.key === "sceneOutline"
                                                            ? 110 : 84
                                    text: projectController.currentProjectStory[modelData.key] || ""
                                    placeholderText: modelData.hint
                                    wrapMode: TextEdit.Wrap
                                    selectByMouse: true
                                    onTextChanged: if (activeFocus)
                                                       projectController.updateDraftField(
                                                           modelData.key, text)
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 16
                            rowSpacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: qsTr("题材"); color: secondaryText; font.pixelSize: 12 }
                                TextField {
                                    Accessible.name: qsTr("全剧题材")
                                    objectName: "briefGenreField"
                                    Layout.fillWidth: true
                                    text: projectController.briefGenre
                                    placeholderText: qsTr("待决定")
                                    selectByMouse: true
                                    onTextEdited: projectController.updateDraftField("genre", text)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: qsTr("主题"); color: secondaryText; font.pixelSize: 12 }
                                TextField {
                                    Accessible.name: qsTr("全剧主题")
                                    Layout.fillWidth: true
                                    text: projectController.briefTheme
                                    placeholderText: qsTr("待决定")
                                    selectByMouse: true
                                    onTextEdited: projectController.updateDraftField("theme", text)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: qsTr("目标受众"); color: secondaryText; font.pixelSize: 12 }
                                TextField {
                                    Accessible.name: qsTr("全剧目标受众")
                                    Layout.fillWidth: true
                                    text: projectController.briefTargetAudience
                                    placeholderText: qsTr("待决定")
                                    selectByMouse: true
                                    onTextEdited: projectController.updateDraftField("targetAudience", text)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: qsTr("情绪基调"); color: secondaryText; font.pixelSize: 12 }
                                TextField {
                                    Accessible.name: qsTr("全剧情绪基调")
                                    Layout.fillWidth: true
                                    text: projectController.briefTone
                                    placeholderText: qsTr("待决定")
                                    selectByMouse: true
                                    onTextEdited: projectController.updateDraftField("tone", text)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: qsTr("目标时长"); color: secondaryText; font.pixelSize: 12 }
                                TextField {
                                    Accessible.name: qsTr("全剧目标时长")
                                    Layout.fillWidth: true
                                    text: projectController.briefTargetDuration
                                    placeholderText: qsTr("如：约 3 分钟；待决定")
                                    selectByMouse: true
                                    onTextEdited: projectController.updateDraftField("targetDuration", text)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: qsTr("创作语言"); color: secondaryText; font.pixelSize: 12 }
                                TextField {
                                    Accessible.name: qsTr("全剧语言")
                                    Layout.fillWidth: true
                                    text: projectController.briefLanguage
                                    placeholderText: qsTr("中文")
                                    selectByMouse: true
                                    onTextEdited: projectController.updateDraftField("language", text)
                                }
                            }

                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: qsTr("平台方向"); color: secondaryText; font.pixelSize: 12 }
                                TextField {
                                    Accessible.name: qsTr("全剧发布方向")
                                    Layout.fillWidth: true
                                    text: projectController.briefPlatformDirection
                                    placeholderText: qsTr("可留空，待决定")
                                    selectByMouse: true
                                    onTextEdited: projectController.updateDraftField("platformDirection", text)
                                }
                            }
                        }

                        Text {
                            text: qsTr("必须包含")
                            color: secondaryText
                            font.pixelSize: 12
                        }

                        TextArea {
                            Accessible.name: qsTr("全剧必须包含的元素")
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            Layout.fillWidth: true
                            Layout.preferredHeight: 72
                            text: projectController.briefRequiredElements
                            placeholderText: qsTr("没有特别要求可留空。")
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            onTextChanged: {
                                if (activeFocus) {
                                    projectController.updateDraftField("requiredElements", text)
                                }
                            }
                        }

                        Text {
                            text: qsTr("不要包含")
                            color: secondaryText
                            font.pixelSize: 12
                        }

                        TextArea {
                            Accessible.name: qsTr("全剧禁止包含的元素")
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            Layout.fillWidth: true
                            Layout.preferredHeight: 72
                            text: projectController.briefForbiddenElements
                            placeholderText: qsTr("没有特别限制可留空。")
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            onTextChanged: {
                                if (activeFocus) {
                                    projectController.updateDraftField("forbiddenElements", text)
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    id: scenePanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: sceneContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: sceneContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                            text: qsTr("场次信息 · ") + projectController.currentEpisodeTitle
                                color: primaryText
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                Layout.fillWidth: true
                            }
                            Button {
                                icon.source: "icons/plus.svg"
                                objectName: "addSceneButton"
                                text: qsTr("新增场次")
                                onClicked: projectController.createScene()
                            }
                            Button {
                                objectName: "extractScenesButton"
                                text: qsTr("从剧本提取…")
                                onClicked: sceneExtractionDialog.showPreview()
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("按场次组织剧本内容。删除场次会将其段落保留为未关联场次，不会丢弃正文。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Repeater {
                            id: scenesRepeater
                            model: projectController.scenes
                            delegate: ColumnLayout {
                                required property var modelData
                                readonly property var pendingImpacts: projectController.storyImpacts.filter(item =>
                                    item.targetType === "scene" && item.sceneId === modelData.id
                                    && item.episodeId === projectController.currentEpisodeId && item.reviewStatus === "open")
                                Layout.fillWidth: true
                                spacing: 7
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: qsTr("场次 %1").arg(modelData.sortOrder + 1)
                                        color: secondaryText
                                        font.pixelSize: 12
                                    }
                                    TextField {
                                        Accessible.name: qsTr("场次标题：%1").arg(modelData.title)
                                        Layout.fillWidth: true
                                        text: modelData.title
                                        placeholderText: qsTr("场次标题（可待决定）")
                                        selectByMouse: true
                                        onEditingFinished: projectController.updateSceneTitle(
                                                               modelData.id, text)
                                    }
                                    Text {
                                        text: modelData.contentStatus === "suggestion"
                                              ? qsTr("建议，待确认")
                                              : window.contentStatuses[window.contentStatusIndex(
                                                    modelData.contentStatus)].label
                                        color: secondaryText
                                        font.pixelSize: 12
                                    }
                                    ComboBox {
                                        Accessible.name: qsTr("%1的确认状态").arg(modelData.title)
                                        objectName: "sceneStatusCombo_" + modelData.id
                                        model: window.contentStatuses
                                        textRole: "label"
                                        currentIndex: window.contentStatusIndex(modelData.contentStatus)
                                        onActivated: projectController.setSceneContentStatus(
                                                         modelData.id,
                                                         window.contentStatuses[currentIndex].key)
                                    }
                                    Button {
                                        text: qsTr("历史")
                                        onClicked: {
                                            const history = projectController.sceneHistory(modelData.id)
                                            historyDialog.snapshotText = JSON.stringify(history, null, 2)
                                            historyDialog.open()
                                        }
                                    }
                                    Button {
                                        text: qsTr("复制场次")
                                        onClicked: projectController.duplicateScene(modelData.id)
                                    }
                                    Button {
                                        Accessible.name: qsTr("上移当前项")
                                        text: "↑"
                                        onClicked: projectController.moveScene(modelData.id, -1)
                                    }
                                    Button {
                                        Accessible.name: qsTr("下移当前项")
                                        text: "↓"
                                        onClicked: projectController.moveScene(modelData.id, 1)
                                    }
                                    Button {
                                        text: qsTr("移除")
                                        onClicked: {
                                            window.pendingSceneRemovalId = modelData.id
                                            removeSceneDialog.open()
                                        }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Button {
                                        objectName: "editSceneDetails_" + modelData.id
                                        text: qsTr("编辑场次信息…")
                                        onClicked: sceneDetailsDialog.showScene(modelData.id)
                                    }
                                    Button {
                                        objectName: "generateVideosForScene_" + modelData.id
                                        text: qsTr("批量生成本场镜头")
                                        enabled: projectController.shots.some(
                                            shot => shot.sceneId === modelData.id)
                                        onClicked: videoGenerationDialog.showScene(modelData)
                                    }
                                    Button {
                                        text: qsTr("拆合场次…")
                                        onClicked: sceneStructureMenu.popup()
                                        Menu {
                                            id: sceneStructureMenu
                                            MenuItem { text: qsTr("按段落拆成两场…"); onTriggered: storyStructureDialog.showOperation("split_scene", modelData.id) }
                                            MenuItem { text: qsTr("合并下一场…"); onTriggered: storyStructureDialog.showOperation("merge_scene", modelData.id) }
                                        }
                                    }
                                    Button {
                                        objectName: "reviewSceneChanges_" + modelData.id
                                        visible: pendingImpacts.length > 0
                                        text: qsTr("待复核 %1 · 查看变化").arg(pendingImpacts.length)
                                        onClicked: window.openSceneReview(projectController.currentEpisodeId, pendingImpacts[0].id)
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: qsTr("地点：%1 · 时间：%2")
                                              .arg(modelData.breakdown.location || qsTr("待决定"))
                                              .arg(modelData.breakdown.timeOfDay || qsTr("待决定"))
                                        textFormat: Text.PlainText
                                        color: secondaryText
                                        wrapMode: Text.Wrap
                                        maximumLineCount: 2
                                        elide: Text.ElideRight
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    TextField {
                                        Accessible.name: qsTr("%1的场次目标").arg(modelData.title)
                                        id: sceneGoalInput
                                        objectName: "sceneGoal_" + modelData.id
                                        Layout.fillWidth: true
                                        text: modelData.goal
                                        placeholderText: qsTr("本场目标（可留空）")
                                        selectByMouse: true
                                        onEditingFinished: projectController.updateSceneQualityFields(
                                                               modelData.id, text,
                                                               sceneConflictInput.text,
                                                               sceneDurationInput.text)
                                    }
                                    TextField {
                                        Accessible.name: qsTr("%1的冲突或转折").arg(modelData.title)
                                        id: sceneConflictInput
                                        objectName: "sceneConflictOrTurn_" + modelData.id
                                        Layout.fillWidth: true
                                        text: modelData.conflictOrTurn
                                        placeholderText: qsTr("阻碍 / 冲突 / 转折（可留空）")
                                        selectByMouse: true
                                        onEditingFinished: projectController.updateSceneQualityFields(
                                                               modelData.id, sceneGoalInput.text,
                                                               text, sceneDurationInput.text)
                                    }
                                    TextField {
                                        Accessible.name: qsTr("%1的目标秒数").arg(modelData.title)
                                        id: sceneDurationInput
                                        objectName: "sceneTargetDuration_" + modelData.id
                                        Layout.preferredWidth: 150
                                        text: modelData.targetDurationSeconds > 0
                                              ? String(modelData.targetDurationSeconds) : ""
                                        placeholderText: qsTr("目标秒数（可选）")
                                        validator: IntValidator { bottom: 1; top: 86400 }
                                        selectByMouse: true
                                        onEditingFinished: projectController.updateSceneQualityFields(
                                                               modelData.id, sceneGoalInput.text,
                                                               sceneConflictInput.text, text)
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    id: scriptPanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: scriptContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: scriptContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 12

                        RowLayout {
                            Button {
                                icon.source: "icons/import.svg"
                                objectName: "importScriptButton"
                                text: qsTr("导入剧本文档")
                                onClicked: scriptImportFileDialog.open()
                            }
                            Button {
                                icon.source: "icons/export.svg"
                                objectName: "exportScriptButton"
                                text: qsTr("导出剧本")
                                onClicked: scriptExportDialog.open()
                            }
                            Label {
                                text: qsTr("先校正，再追加到选定剧集；保留原文件和导入前原稿。")
                                color: secondaryText
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                        }
                        Repeater {
                            model: projectController.documentImports
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Label {
                                    text: qsTr("已导入：") + modelData.sourceName
                                    color: secondaryText
                                    Layout.fillWidth: true
                                    elide: Text.ElideMiddle
                                }
                                Button {
                                    text: qsTr("打开保留原件")
                                    onClicked: {
                                        const url = projectController.importedSourceUrl(modelData.id)
                                        if (url.toString().length > 0) Qt.openUrlExternally(url)
                                    }
                                }
                                Button {
                                    text: qsTr("查看校正记录")
                                    onClicked: {
                                        let lines = [qsTr("导入文件：") + modelData.sourceName,
                                                     qsTr("追加到：") + modelData.report.targetTitle]
                                        for (const row of modelData.report.blocks) {
                                            lines.push("\n" + row.location + " · " + window.scriptBlockTypeLabel(row.type)
                                                       + (row.included ? qsTr(" · 已采用") : qsTr(" · 未采用")),
                                                       qsTr("原文：\n") + row.original,
                                                       qsTr("校正稿：\n") + row.text)
                                        }
                                        historyDialog.snapshotText = lines.join("\n")
                                        historyDialog.open()
                                    }
                                }
                                Button {
                                    objectName: "recoverImportSource_" + modelData.id
                                    text: qsTr("重新提供原件")
                                    onClicked: importSourceRecoveryDialog.openFor(modelData, this)
                                }
                            }
                        }

                        Text {
                            text: qsTr("故事 / 剧本正文")
                                  + (projectController.currentProjectType === "series"
                                     ? qsTr(" · ") + projectController.currentEpisodeTitle
                                     : "")
                            color: primaryText
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 8
                            Button { objectName: "openDialogueManager"; icon.source: "icons/voice.svg"; text: qsTr("逐句对白与表演要求…"); onClicked: dialogueManagerDialog.open() }
                            Button { objectName: "openSoundManager"; icon.source: "icons/audio.svg"; text: qsTr("音乐、环境声与音效…"); onClicked: soundManagerDialog.showManager() }
                            Button { objectName: "openVoiceAuthorizations"; text: qsTr("声音授权记录…"); onClicked: voiceAuthorizationDialog.showManager() }
                            Button { objectName: "openSequenceManager"; icon.source: "icons/cut.svg"; text: qsTr("多镜头剪辑版本…"); onClicked: sequenceManagerDialog.showManager() }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: projectController.scriptTextEditable
                                  ? qsTr("可继续使用自由文本，也可以添加语义段落，把剧本整理为场景标题、动作、角色和对白等结构。")
                                  : qsTr("每段内容都可独立编辑、排序、复制、拆分、合并并查看历史。变更会先作为草稿保存。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            ComboBox {
                                Accessible.name: qsTr("新段落类型")
                                id: newScriptBlockTypeCombo
                                objectName: "newScriptBlockTypeCombo"
                                Layout.preferredWidth: 160
                                model: window.scriptBlockTypes
                                textRole: "label"
                                currentIndex: window.scriptBlockTypeIndex(window.newScriptBlockType)
                                onActivated: window.newScriptBlockType =
                                                 window.scriptBlockTypes[currentIndex].key
                            }
                            ComboBox {
                                Accessible.name: qsTr("新段落所属场次")
                                id: newScriptSceneCombo
                                objectName: "newScriptSceneCombo"
                                Layout.fillWidth: true
                                model: window.scriptSceneOptions
                                textRole: "title"
                                currentIndex: window.scriptSceneIndex(window.newScriptSceneId)
                                onActivated: window.newScriptSceneId =
                                                 window.scriptSceneOptions[currentIndex].id
                            }
                            Button {
                                objectName: "addScriptBlockButton"
                                text: qsTr("添加剧本段落")
                                primaryAction: true
                                onClicked: projectController.createScriptBlock(
                                               window.newScriptBlockType,
                                               window.scriptSceneOptions[
                                                   newScriptSceneCombo.currentIndex].id)
                            }
                        }

                        TextArea {
                            Accessible.name: qsTr("本集剧本正文")
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            id: scriptTextField
                            objectName: "scriptTextField"
                            padding: 18
                            font.pixelSize: 16
                            visible: projectController.scriptTextEditable
                            Layout.fillWidth: true
                            Layout.preferredHeight: 360
                            text: projectController.scriptText
                            placeholderText: qsTr("输入剧本正文；或添加语义段落开始结构化创作。")
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            onTextChanged: {
                                if (activeFocus) {
                                    projectController.updateDraftField("scriptText", text)
                                }
                            }
                        }

                        Repeater {
                            id: scriptBlockRepeater
                            objectName: "scriptBlockRepeater"
                            visible: !projectController.scriptTextEditable
                            model: projectController.scriptBlocks
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                implicitHeight: blockContent.implicitHeight + 18
                                radius: 7
                                color: raisedColor
                                border.color: borderColor

                                ColumnLayout {
                                    id: blockContent
                                    anchors.fill: parent
                                    anchors.margins: 9
                                    spacing: 7

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: qsTr("段落 %1 · %2")
                                                  .arg(modelData.sortOrder + 1)
                                                  .arg(window.scriptBlockTypeLabel(modelData.blockType))
                                            color: accentColor
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                        }
                                        ComboBox {
                                            Accessible.name: qsTr("第%1段类型").arg(modelData.sortOrder + 1)
                                            objectName: "scriptBlockType_" + modelData.id
                                            model: window.scriptBlockTypes
                                            textRole: "label"
                                            currentIndex: window.scriptBlockTypeIndex(
                                                              modelData.blockType)
                                            onActivated: projectController.updateScriptBlock(
                                                             modelData.id,
                                                             window.scriptBlockTypes[currentIndex].key,
                                                             blockEditor.text)
                                        }
                                        ComboBox {
                                            Accessible.name: qsTr("第%1段确认状态").arg(modelData.sortOrder + 1)
                                            objectName: "scriptBlockStatus_" + modelData.id
                                            model: window.contentStatuses
                                            textRole: "label"
                                            currentIndex: window.contentStatusIndex(
                                                              modelData.contentStatus)
                                            onActivated: projectController.setScriptBlockStatus(
                                                             modelData.id,
                                                             window.contentStatuses[currentIndex].key)
                                        }
                                        Button {
                                            text: qsTr("历史")
                                            onClicked: {
                                                const history = projectController.scriptBlockHistory(
                                                                    modelData.id)
                                                historyDialog.snapshotText = JSON.stringify(
                                                            history, null, 2)
                                                historyDialog.open()
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: qsTr("所属场次")
                                            color: secondaryText
                                            font.pixelSize: 12
                                        }
                                        ComboBox {
                                            Accessible.name: qsTr("第%1段所属场次").arg(modelData.sortOrder + 1)
                                            objectName: "scriptBlockScene_" + modelData.id
                                            Layout.fillWidth: true
                                            model: window.scriptSceneOptions
                                            textRole: "title"
                                            currentIndex: window.scriptSceneIndex(modelData.sceneId)
                                            onActivated: projectController.setScriptBlockScene(
                                                             modelData.id,
                                                             window.scriptSceneOptions[currentIndex].id)
                                        }
                                        Button {
                                            Accessible.name: qsTr("上移当前项")
                                            text: "↑"
                                            enabled: modelData.sortOrder > 0
                                            onClicked: projectController.moveScriptBlock(
                                                           modelData.id, -1)
                                        }
                                        Button {
                                            Accessible.name: qsTr("下移当前项")
                                            text: "↓"
                                            enabled: modelData.sortOrder
                                                     < projectController.scriptBlocks.length - 1
                                            onClicked: projectController.moveScriptBlock(
                                                           modelData.id, 1)
                                        }
                                        Button {
                                            text: qsTr("复制")
                                            onClicked: projectController.duplicateScriptBlock(
                                                           modelData.id)
                                        }
                                        Button {
                                            text: qsTr("拆分")
                                            onClicked: projectController.splitScriptBlock(
                                                           modelData.id, blockEditor.cursorPosition)
                                        }
                                    }

                                    TextArea {
                                        Accessible.name: qsTr("第%1段正文").arg(modelData.sortOrder + 1)
                                        Keys.priority: Keys.BeforeItem
                                        Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                        Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                        id: blockEditor
                                        objectName: "scriptBlockEditor_" + modelData.id
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: Math.max(72,
                                                                        Math.min(180,
                                                                                 contentHeight + 24))
                                        text: modelData.text
                                        placeholderText: qsTr("输入这段内容；拆分时先把光标放在要拆分的位置。")
                                        wrapMode: TextEdit.Wrap
                                        selectByMouse: true
                                        onTextChanged: if (activeFocus)
                                                           projectController.updateScriptBlock(
                                                               modelData.id,
                                                               modelData.blockType, text)
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Button {
                                            text: qsTr("合并到上一段")
                                            enabled: index > 0
                                                     && projectController.scriptBlocks[index - 1].sceneId
                                                        === modelData.sceneId
                                                     && projectController.scriptBlocks[index - 1].blockType
                                                        === modelData.blockType
                                                     && projectController.scriptBlocks[index - 1].contentStatus
                                                        === modelData.contentStatus
                                            onClicked: projectController.mergeScriptBlocks(
                                                           projectController.scriptBlocks[index - 1].id,
                                                           modelData.id)
                                        }
                                        Button {
                                            text: qsTr("合并下一段")
                                            enabled: index + 1 < projectController.scriptBlocks.length
                                                     && projectController.scriptBlocks[index + 1].sceneId
                                                        === modelData.sceneId
                                                     && projectController.scriptBlocks[index + 1].blockType
                                                        === modelData.blockType
                                                     && projectController.scriptBlocks[index + 1].contentStatus
                                                        === modelData.contentStatus
                                            onClicked: projectController.mergeScriptBlocks(
                                                           modelData.id,
                                                           projectController.scriptBlocks[index + 1].id)
                                        }
                                        Item { Layout.fillWidth: true }
                                        Button {
                                            text: qsTr("删除段落")
                                            onClicked: projectController.removeScriptBlock(modelData.id)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    id: storyboardPanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: storyboardContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: storyboardContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10

                        Text {
                            text: qsTr("分镜与视觉参考")
                            color: primaryText
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("手工设计镜头画面、时长和专业字段，关联剧本段落、设定与可复用的文字参考。镜头顺序可调整，关联仍跟随原镜头。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            ComboBox {
                                Accessible.name: qsTr("新镜头所属场次")
                                id: newShotSceneCombo
                                objectName: "newShotSceneCombo"
                                Layout.fillWidth: true
                                model: window.storyboardSceneOptions
                                textRole: "title"
                                currentIndex: Math.max(0, window.storyboardSceneOptions.findIndex(
                                    entry => entry.id === window.newShotSceneId))
                                onActivated: window.newShotSceneId =
                                                 window.storyboardSceneOptions[currentIndex].id
                            }
                            Button {
                                icon.source: "icons/plus.svg"
                                objectName: "createShotButton"
                                text: qsTr("添加镜头")
                                enabled: window.storyboardSceneOptions.length > 0
                                onClicked: projectController.createShot(
                                               window.storyboardSceneOptions[newShotSceneCombo.currentIndex].id)
                            }
                            ComboBox {
                                Accessible.name: qsTr("新视觉参考所属场次")
                                id: newReferenceSceneCombo
                                objectName: "newReferenceSceneCombo"
                                Layout.fillWidth: true
                                model: window.storyboardSceneOptions
                                textRole: "title"
                                currentIndex: Math.max(0, window.storyboardSceneOptions.findIndex(
                                    entry => entry.id === window.newVisualReferenceSceneId))
                                onActivated: window.newVisualReferenceSceneId =
                                                 window.storyboardSceneOptions[currentIndex].id
                            }
                            Button {
                                objectName: "createVisualReferenceButton"
                                text: qsTr("添加文字参考")
                                enabled: window.storyboardSceneOptions.length > 0
                                onClicked: projectController.createVisualReference(
                                               window.storyboardSceneOptions[
                                                   newReferenceSceneCombo.currentIndex].id)
                            }
                        }

                        Repeater {
                            id: shotsRepeater
                            objectName: "shotsRepeater"
                            model: projectController.shots
                            delegate: Rectangle {
                                id: shotCard
                                required property var modelData
                                property var shotInfo: modelData
                                property alias sceneSelector: shotSceneCombo
                                Layout.fillWidth: true
                                implicitHeight: shotContent.implicitHeight + 18
                                radius: 7
                                color: raisedColor
                                border.color: borderColor

                                ColumnLayout {
                                    id: shotContent
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 7
                                    RowLayout {
                                        Layout.fillWidth: true
                                        TextField {
                                            Accessible.name: qsTr("镜头标题：%1").arg(shotCard.shotInfo.title)
                                            id: shotTitleField
                                            objectName: "shotTitle_" + shotCard.shotInfo.id
                                            Layout.fillWidth: true
                                            text: shotCard.shotInfo.title
                                            placeholderText: qsTr("镜头标题")
                                            onTextChanged: if (activeFocus)
                                                projectController.updateShot(
                                                    shotCard.shotInfo.id, text,
                                                    shotDescriptionField.text)
                                        }
                                        ComboBox {
                                            Accessible.name: qsTr("%1的所属场次").arg(shotCard.shotInfo.title)
                                            id: shotSceneCombo
                                            objectName: "shotScene_" + shotCard.shotInfo.id
                                            Layout.preferredWidth: 160
                                            model: projectController.scenes
                                            textRole: "title"
                                            currentIndex: projectController.scenes.findIndex(
                                                scene => scene.id === shotCard.shotInfo.sceneId)
                                            onActivated: projectController.setShotScene(
                                                shotCard.shotInfo.id, projectController.scenes[currentIndex].id)
                                        }
                                        ComboBox {
                                            Accessible.name: qsTr("%1的确认状态").arg(shotCard.shotInfo.title)
                                            objectName: "shotStatus_" + shotCard.shotInfo.id
                                            model: window.contentStatuses
                                            textRole: "label"
                                            currentIndex: window.contentStatusIndex(
                                                shotCard.shotInfo.contentStatus)
                                            onActivated: projectController.setShotContentStatus(
                                                shotCard.shotInfo.id,
                                                window.contentStatuses[currentIndex].key)
                                        }
                                        Button {
                                            text: qsTr("删除镜头")
                                            onClicked: projectController.removeShot(
                                                shotCard.shotInfo.id)
                                        }
                                    }
                                    ShotWorkflowControl {
                                        Layout.fillWidth: true
                                        projects: projectController
                                        shot: shotCard.shotInfo
                                    }
                                    TextArea {
                                        Accessible.name: qsTr("%1的画面描述").arg(shotCard.shotInfo.title)
                                        Keys.priority: Keys.BeforeItem
                                        Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                        Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                        id: shotDescriptionField
                                        objectName: "shotDescription_" + shotCard.shotInfo.id
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 70
                                        text: shotCard.shotInfo.description
                                        placeholderText: qsTr("画面主体、动作、构图或镜头运动描述")
                                        wrapMode: TextEdit.Wrap
                                        onTextChanged: if (activeFocus)
                                            projectController.updateShot(
                                                shotCard.shotInfo.id, shotTitleField.text, text)
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: qsTr("镜头 %1 · %2").arg(shotCard.shotInfo.sortOrder + 1)
                                                .arg(shotCard.shotInfo.design.durationSeconds > 0
                                                    ? qsTr("预计 %1 秒").arg(shotCard.shotInfo.design.durationSeconds)
                                                    : qsTr("时长待决定"))
                                            color: secondaryText
                                            wrapMode: Text.Wrap
                                        }
                                        Button {
                                            objectName: "editShotDesign_" + shotCard.shotInfo.id
                                            text: qsTr("镜头设计…")
                                            onClicked: shotDesignDialog.showShot(shotCard.shotInfo)
                                        }
                                        Button {
                                            objectName: "reviewVideoCandidates_" + shotCard.shotInfo.id
                                            Accessible.name: qsTr("审核镜头 %1 的视频候选")
                                                .arg(shotCard.shotInfo.title)
                                            text: qsTr("视频候选…")
                                            onClicked: videoCandidateReviewDialog.showShot(shotCard.shotInfo)
                                        }
                                        Button {
                                            objectName: "generateVideoForShot_" + shotCard.shotInfo.id
                                            Accessible.name: qsTr("为镜头 %1 生成视频").arg(shotCard.shotInfo.title)
                                            text: qsTr("生成视频…")
                                            onClicked: videoGenerationDialog.showShot(shotCard.shotInfo)
                                        }
                                        Button {
                                            text: qsTr("复制/拆合…")
                                            onClicked: shotStructureMenu.popup()
                                            Menu {
                                                id: shotStructureMenu
                                                MenuItem { text: qsTr("复制镜头…"); onTriggered: storyStructureDialog.showOperation("copy_shot", shotCard.shotInfo.id) }
                                                MenuItem { text: qsTr("按时长拆分…"); onTriggered: storyStructureDialog.showOperation("split_shot", shotCard.shotInfo.id) }
                                                MenuItem { text: qsTr("合并下一镜头…"); onTriggered: storyStructureDialog.showOperation("merge_shot", shotCard.shotInfo.id) }
                                            }
                                        }
                                        Button {
                                            objectName: "moveShotUp_" + shotCard.shotInfo.id
                                            text: qsTr("上移")
                                            enabled: shotCard.shotInfo.sortOrder > 0
                                            onClicked: projectController.moveShot(shotCard.shotInfo.id, -1)
                                        }
                                        Button {
                                            objectName: "moveShotDown_" + shotCard.shotInfo.id
                                            text: qsTr("下移")
                                            enabled: shotCard.shotInfo.sortOrder < projectController.shots.length - 1
                                            onClicked: projectController.moveShot(shotCard.shotInfo.id, 1)
                                        }
                                    }
                                    ShotAssociationsPanel {
                                        Layout.fillWidth: true
                                        projects: projectController
                                        shot: shotCard.shotInfo
                                        scriptBlockTypes: window.scriptBlockTypes
                                        bibleTypes: window.bibleTypes
                                        bibleCertaintyStatuses: window.bibleCertaintyStatuses
                                    }
                                }
                            }
                        }

                        Repeater {
                            id: visualReferencesRepeater
                            objectName: "visualReferencesRepeater"
                            model: projectController.visualReferences
                            delegate: Rectangle {
                                id: visualReferenceCard
                                required property var modelData
                                property var referenceInfo: modelData
                                property alias splitDialog: visualReferenceSplitDialog
                                Layout.fillWidth: true
                                implicitHeight: referenceContent.implicitHeight + 18
                                radius: 7
                                color: raisedColor
                                border.color: borderColor

                                ColumnLayout {
                                    id: referenceContent
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 7
                                    RowLayout {
                                        Layout.fillWidth: true
                                        TextField {
                                            Accessible.name: qsTr("视觉参考标题：%1").arg(visualReferenceCard.referenceInfo.title)
                                            id: referenceTitleField
                                            objectName: "visualReferenceTitle_"
                                                            + visualReferenceCard.referenceInfo.id
                                            Layout.fillWidth: true
                                            text: visualReferenceCard.referenceInfo.title
                                            onTextChanged: if (activeFocus)
                                                projectController.updateVisualReference(
                                                    visualReferenceCard.referenceInfo.id, text,
                                                    referenceDescriptionField.text,
                                                    window.visualReferenceUsages[
                                                        referenceUsageCombo.currentIndex].key)
                                        }
                                        Text {
                                            text: window.sceneLabel(
                                                visualReferenceCard.referenceInfo.sceneId)
                                            color: secondaryText
                                            font.pixelSize: 12
                                        }
                                        ComboBox {
                                            Accessible.name: qsTr("%1的参考用途").arg(visualReferenceCard.referenceInfo.title)
                                            id: referenceUsageCombo
                                            objectName: "visualReferenceUsage_"
                                                            + visualReferenceCard.referenceInfo.id
                                            model: window.visualReferenceUsages
                                            textRole: "label"
                                            currentIndex: window.visualReferenceUsageIndex(
                                                visualReferenceCard.referenceInfo.usage)
                                            onActivated: projectController.updateVisualReference(
                                                visualReferenceCard.referenceInfo.id,
                                                referenceTitleField.text,
                                                referenceDescriptionField.text,
                                                window.visualReferenceUsages[currentIndex].key)
                                        }
                                        Button {
                                            text: qsTr("删除参考")
                                            onClicked: projectController.removeVisualReference(
                                                visualReferenceCard.referenceInfo.id)
                                        }
                                        Button {
                                            text: qsTr("图片与来源…")
                                            onClicked: visualAssetsDialog.showReference(visualReferenceCard.referenceInfo.id)
                                        }
                                        Button {
                                            objectName: "splitVisualReference_"
                                                + visualReferenceCard.referenceInfo.id
                                            text: qsTr("拆分到单个镜头…")
                                            enabled: visualReferenceCard.referenceInfo.shotIds.length > 0
                                            onClicked: visualReferenceSplitDialog.openForReference(
                                                visualReferenceCard.referenceInfo.id)
                                        }
                                    }
                                    TextArea {
                                        Accessible.name: qsTr("%1的参考描述").arg(visualReferenceCard.referenceInfo.title)
                                        Keys.priority: Keys.BeforeItem
                                        Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                        Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                        id: referenceDescriptionField
                                        objectName: "visualReferenceDescription_"
                                                        + visualReferenceCard.referenceInfo.id
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 70
                                        text: visualReferenceCard.referenceInfo.description
                                        placeholderText: qsTr("记录希望保持的角色外观、色彩、光线或构图特点")
                                        wrapMode: TextEdit.Wrap
                                        onTextChanged: if (activeFocus)
                                            projectController.updateVisualReference(
                                                visualReferenceCard.referenceInfo.id,
                                                referenceTitleField.text, text,
                                                window.visualReferenceUsages[
                                                    referenceUsageCombo.currentIndex].key)
                                    }
                                    Text {
                                        text: qsTr("复用于镜头")
                                        color: secondaryText
                                        font.pixelSize: 12
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        Repeater {
                                            model: projectController.shots
                                            delegate: CheckBox {
                                                required property var modelData
                                                objectName: "visualReferenceShotLink_"
                                                             + visualReferenceCard.referenceInfo.id + "_"
                                                             + modelData.id
                                                text: modelData.title
                                                checked: visualReferenceCard.referenceInfo.shotIds.includes(
                                                             modelData.id)
                                                onToggled: projectController.setVisualReferenceShot(
                                                    visualReferenceCard.referenceInfo.id,
                                                    modelData.id, checked)
                                            }
                                        }
                                    }
                                    Text {
                                        text: qsTr("关联创作圣经条目")
                                        color: secondaryText
                                        font.pixelSize: 12
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        Repeater {
                                            model: projectController.bibleItems
                                            delegate: CheckBox {
                                                required property var modelData
                                                objectName: "visualReferenceBibleItemLink_"
                                                             + visualReferenceCard.referenceInfo.id + "_"
                                                             + modelData.id
                                                text: modelData.name
                                                checked: visualReferenceCard.referenceInfo.bibleItemIds.includes(
                                                             modelData.id)
                                                onToggled: projectController.setVisualReferenceBibleItem(
                                                    visualReferenceCard.referenceInfo.id,
                                                    modelData.id, checked)
                                            }
                                        }
                                    }
                                }
                                VisualReferenceSplitDialog {
                                    id: visualReferenceSplitDialog
                                    controller: projectController
                                }
                            }
                        }
                        Text {
                            visible: projectController.shots.length === 0
                                     && projectController.visualReferences.length === 0
                            text: qsTr("尚未记录镜头或视觉参考。")
                            color: secondaryText
                            font.pixelSize: 12
                        }
                    }
                }

                Rectangle {
                    id: scriptVersionsPanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: scriptVersionsContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: scriptVersionsContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10

                        Text {
                            text: qsTr("剧本版本与语言")
                            color: primaryText
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("版本相互独立。译稿从当前剧本或所选版本复制结构与段落，修改译稿不会改动原稿。恢复前会显示差异，并自动保留恢复前的当前剧本。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            TextField {
                                Accessible.name: qsTr("新版本语言")
                                id: scriptVersionLanguageField
                                objectName: "scriptVersionLanguageField"
                                Layout.preferredWidth: 150
                                text: window.scriptVersionLanguage
                                placeholderText: qsTr("版本语言")
                                selectByMouse: true
                                onTextEdited: window.scriptVersionLanguage = text
                            }
                            ComboBox {
                                Accessible.name: qsTr("新版本类型")
                                id: scriptVersionTypeCombo
                                objectName: "scriptVersionTypeCombo"
                                model: window.scriptVersionTypes
                                textRole: "label"
                                currentIndex: window.scriptVersionTypeIndex(
                                                  window.scriptVersionType)
                                onActivated: window.scriptVersionType =
                                                 window.scriptVersionTypes[currentIndex].key
                            }
                            ComboBox {
                                Accessible.name: qsTr("新版本原稿来源")
                                id: scriptVersionSourceCombo
                                objectName: "scriptVersionSourceCombo"
                                Layout.fillWidth: true
                                model: window.scriptVersionSourceOptions
                                textRole: "title"
                                currentIndex: window.scriptVersionSourceIndex(
                                                  window.scriptVersionSourceId)
                                onActivated: window.scriptVersionSourceId =
                                                 window.scriptVersionSourceOptions[currentIndex].id
                            }
                            Button {
                                objectName: "createScriptVersionButton"
                                text: qsTr("创建独立版本")
                                primaryAction: true
                                onClicked: projectController.createScriptVersion(
                                               scriptVersionLanguageField.text,
                                               window.scriptVersionType,
                                               scriptVersionSourceCombo.currentIndex === 0
                                                   ? ""
                                                   : window.scriptVersionSourceOptions[
                                                         scriptVersionSourceCombo.currentIndex].id)
                            }
                        }

                        Repeater {
                            id: scriptVersionsRepeater
                            objectName: "scriptVersionsRepeater"
                            model: projectController.scriptVersions
                            delegate: Rectangle {
                                id: scriptVersionCard
                                required property var modelData
                                property var versionInfo: modelData
                                Layout.fillWidth: true
                                implicitHeight: versionContent.implicitHeight + 18
                                radius: 7
                                color: raisedColor
                                border.color: borderColor

                                ColumnLayout {
                                    id: versionContent
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 8

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.language + " · "
                                                  + window.scriptVersionTypeLabel(
                                                        modelData.versionType)
                                            color: accentColor
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                        }
                                        ComboBox {
                                            Accessible.name: qsTr("%1版本的确认状态").arg(modelData.language)
                                            objectName: "scriptVersionStatus_" + modelData.id
                                            model: window.scriptVersionStatuses
                                            textRole: "label"
                                            currentIndex: window.scriptVersionStatusIndex(
                                                              modelData.contentStatus)
                                            onActivated: projectController.setScriptVersionStatus(
                                                             modelData.id,
                                                             window.scriptVersionStatuses[currentIndex].key)
                                        }
                                        Button {
                                            text: qsTr("历史")
                                            onClicked: {
                                                const history = projectController.scriptVersionHistory(
                                                                    modelData.id)
                                                historyDialog.snapshotText = JSON.stringify(
                                                            history, null, 2)
                                                historyDialog.open()
                                            }
                                        }
                                    }

                                    Repeater {
                                        model: scriptVersionCard.versionInfo.blocks
                                        delegate: RowLayout {
                                            required property var modelData
                                            Layout.fillWidth: true
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Text {
                                                    text: qsTr("%1 原文 · %2 · %3 · %4")
                                                          .arg(modelData.sourceLanguage)
                                                          .arg(modelData.sortOrder + 1)
                                                          .arg(window.scriptBlockTypeLabel(
                                                                   modelData.blockType))
                                                          .arg(window.sceneLabel(modelData.sceneId))
                                                    color: secondaryText
                                                    font.pixelSize: 12
                                                }
                                                TextArea {
                                                    Accessible.name: qsTr("%1版本第%2段的来源原文").arg(scriptVersionCard.versionInfo.language).arg(modelData.sortOrder + 1)
                                                    Keys.priority: Keys.BeforeItem
                                                    Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                                    Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                                    objectName: "scriptVersionSourceBlock_"
                                                                 + modelData.id
                                                    Layout.fillWidth: true
                                                    Layout.preferredHeight: Math.max(64,
                                                                                    Math.min(150,
                                                                                             contentHeight + 20))
                                                    text: modelData.sourceText
                                                    readOnly: true
                                                    placeholderText: qsTr("原文暂无对应段落")
                                                    wrapMode: TextEdit.Wrap
                                                    selectByMouse: true
                                                }
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Text {
                                                    text: qsTr("%1 版本")
                                                          .arg(scriptVersionCard.versionInfo.language)
                                                    color: secondaryText
                                                    font.pixelSize: 12
                                                }
                                                TextArea {
                                                    Accessible.name: qsTr("%1版本第%2段正文").arg(scriptVersionCard.versionInfo.language).arg(modelData.sortOrder + 1)
                                                    Keys.priority: Keys.BeforeItem
                                                    Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                                    Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                                    objectName: "scriptVersionBlock_" + modelData.id
                                                    Layout.fillWidth: true
                                                    Layout.preferredHeight: Math.max(64,
                                                                                    Math.min(150,
                                                                                             contentHeight + 20))
                                                    text: modelData.text
                                                    readOnly: scriptVersionCard.versionInfo.contentStatus
                                                              === "archived"
                                                              || scriptVersionCard.versionInfo.contentStatus
                                                                 === "confirmed"
                                                    placeholderText: qsTr("编辑此版本段落")
                                                    wrapMode: TextEdit.Wrap
                                                    selectByMouse: true
                                                    onTextChanged: if (activeFocus)
                                                                       projectController.updateScriptVersionBlock(
                                                                           scriptVersionCard.versionInfo.id,
                                                                           modelData.id, text)
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        ComboBox {
                                            Accessible.name: qsTr("%1版本的比较对象").arg(modelData.language)
                                            objectName: "scriptVersionCompareSource_" + modelData.id
                                            Layout.fillWidth: true
                                            model: window.scriptVersionSourceOptions
                                            textRole: "title"
                                            currentIndex: window.scriptVersionSourceIndex(
                                                              window.scriptVersionCompareSourceId)
                                            onActivated: window.scriptVersionCompareSourceId =
                                                             window.scriptVersionSourceOptions[
                                                                 currentIndex].id
                                        }
                                        Button {
                                            objectName: "compareScriptVersionButton_" + modelData.id
                                            text: qsTr("比较差异")
                                            onClicked: {
                                                window.scriptVersionComparison =
                                                        projectController.compareScriptVersions(
                                                            window.scriptVersionCompareSourceId,
                                                            modelData.id)
                                                versionComparisonDialog.open()
                                            }
                                        }
                                        Button {
                                            objectName: "restoreScriptVersionButton_" + modelData.id
                                            text: qsTr("恢复到当前剧本…")
                                            onClicked: {
                                                window.pendingScriptVersionRestoreId = modelData.id
                                                window.scriptVersionComparison =
                                                        projectController.compareScriptVersions(
                                                            "", modelData.id)
                                                restoreScriptVersionDialog.open()
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: projectController.scriptVersions.length === 0
                            text: qsTr("还没有独立版本。可以从当前剧本创建原稿快照、译稿或用户编辑稿。")
                            color: secondaryText
                            font.pixelSize: 12
                        }
                    }
                }

                Rectangle {
                    id: qualityPanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: qualityContent.implicitHeight + 40
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: qualityContent
                        anchors.fill: parent
                        anchors.margins: 20
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("时长规划与剧本 / 分镜检查")
                                color: primaryText
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                            }
                            Button {
                                objectName: "runQualityCheckButton"
                                text: qsTr("全作品综合检查")
                                primaryAction: true
                                onClicked: projectController.runQualityCheck()
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("估算根据对白与动作文字长度生成，只用于创作规划，不代表成片时长；规则提示需人工判断，不会修改剧本。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        StoryboardCheckControls {
                            objectName: "storyboardCheckControls"
                            Layout.fillWidth: true
                            projects: projectController
                        }

                        Text {
                            visible: window.qualityProjectEstimate.available === true
                            Layout.fillWidth: true
                            text: qsTr("全剧约 %1（估算范围 %2）")
                                  .arg(window.qualityProjectEstimate.display || "")
                                  .arg(window.qualityProjectEstimate.rangeDisplay || "")
                            color: accentColor
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }

                        Text {
                            visible: window.qualityProjectEstimate.basis !== undefined
                            Layout.fillWidth: true
                            text: (window.qualityProjectEstimate.basis || "") + " "
                                  + (window.qualityProjectEstimate.uncertainty || "")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Repeater {
                            model: projectController.qualityReport.episodes || []
                            delegate: Text {
                                required property var modelData
                                Layout.fillWidth: true
                                text: qsTr("%1：%2（范围 %3）")
                                      .arg(modelData.title)
                                      .arg(modelData.estimate.display)
                                      .arg(modelData.estimate.rangeDisplay)
                                color: secondaryText
                                font.pixelSize: 12
                            }
                        }

                        StoryboardDurationReport {
                            objectName: "storyboardDurationReport"
                            Layout.fillWidth: true
                            reportData: projectController.qualityReport.storyboard || ({})
                        }

                        Repeater {
                            model: projectController.qualityReport.findings || []
                            delegate: Rectangle {
                                required property var modelData
                                objectName: "qualityFinding_" + modelData.id
                                Layout.fillWidth: true
                                implicitHeight: findingContent.implicitHeight + 18
                                radius: 7
                                color: raisedColor
                                border.color: borderColor

                                ColumnLayout {
                                    id: findingContent
                                    anchors.fill: parent
                                    anchors.margins: 9
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.location + " · " + modelData.title
                                            color: modelData.status === ""
                                                   ? accentColor : secondaryText
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            wrapMode: Text.WordWrap
                                        }
                                        Text {
                                            text: modelData.status === "addressed"
                                                  ? qsTr("已处理")
                                                  : modelData.status === "ignored"
                                                    ? qsTr("已忽略") : modelData.status === "intentional"
                                                      ? qsTr("有意变化") : qsTr("待复核")
                                            color: secondaryText
                                            font.pixelSize: 12
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.reason
                                        color: primaryText
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.suggestion
                                        color: secondaryText
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Button {
                                            objectName: "openQualityShot_" + modelData.id
                                            visible: !!modelData.shotId
                                            text: modelData.code === "shot_scene_missing" ? qsTr("定位镜头") : qsTr("编辑镜头")
                                            onClicked: window.openQualityShot(modelData)
                                        }
                                        Button {
                                            objectName: "intentionalQuality_" + modelData.id
                                            visible: modelData.category === "storyboard"
                                            text: modelData.status === "intentional" ? qsTr("编辑理由…") : qsTr("有意变化…")
                                            onClicked: qualityIntentionalDialog.showFinding(modelData)
                                        }
                                        Button {
                                            text: qsTr("标记已处理")
                                            enabled: modelData.status !== "addressed"
                                            onClicked: projectController.setQualityFindingStatus(
                                                           modelData.id, "addressed")
                                        }
                                        Button {
                                            objectName: "ignoreQuality_" + modelData.id
                                            text: qsTr("忽略")
                                            enabled: modelData.status !== "ignored"
                                            onClicked: projectController.setQualityFindingStatus(
                                                           modelData.id, "ignored")
                                        }
                                        Button {
                                            objectName: "reopenQuality_" + modelData.id
                                            visible: modelData.status !== ""
                                            text: qsTr("恢复待复核")
                                            onClicked: projectController.setQualityFindingStatus(
                                                           modelData.id, "open")
                                        }
                                    }
                                    Text {
                                        objectName: "qualityReviewReason_" + modelData.id
                                        Layout.fillWidth: true
                                        visible: modelData.status === "intentional"
                                        text: qsTr("保留理由：%1").arg(modelData.reviewReason || "")
                                        textFormat: Text.PlainText
                                        wrapMode: Text.Wrap
                                        color: secondaryText
                                        font.pixelSize: 12
                                    }
                                }
                            }
                        }

                        Text {
                            visible: projectController.qualityReport.findings !== undefined
                                     && projectController.qualityReport.findings.length === 0
                            text: qsTr("本次范围内的检查规则没有发现提示。结果只覆盖报告所示范围，不代表作品已通过质量评审。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                Rectangle {
                    id: storyImpactPanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: storyImpactContent.implicitHeight + 36
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: storyImpactContent
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 8

                        Text {
                            text: qsTr("内容变化影响")
                            color: primaryText
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("设定变化通过文字匹配和已有关系定位；关联剧本变化会提示场次、镜头和参考图片待复核。查看前后证据后，可修改或保留当前内容。没有命中不代表没有影响；当前不分析图片中的实际画面，也不提供完整语义连续性判断。")
                            color: secondaryText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Repeater {
                            objectName: "storyImpactRepeater"
                            model: projectController.storyImpacts
                            delegate: Rectangle {
                                required property var modelData
                                objectName: "storyImpact_" + modelData.id
                                Layout.fillWidth: true
                                implicitHeight: impactContent.implicitHeight + 18
                                radius: 7
                                color: raisedColor
                                border.color: borderColor

                                ColumnLayout {
                                    id: impactContent
                                    anchors.fill: parent
                                    anchors.margins: 9
                                    spacing: 6

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.sourceItemName + " · " + modelData.changeSummary
                                        textFormat: Text.PlainText
                                        color: primaryText
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        wrapMode: Text.WordWrap
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.targetType === "script_block"
                                              ? qsTr("可能相关：%1%2").arg(modelData.episodeTitle)
                                                    .arg(modelData.sceneTitle.length > 0
                                                         ? " · " + modelData.sceneTitle : "")
                                              : modelData.targetType === "shot"
                                                ? qsTr("待复核镜头：%1 · %2").arg(modelData.sceneTitle)
                                                      .arg(modelData.shotTitle)
                                                : modelData.targetType === "scene"
                                                  ? qsTr("待复核场次：%1 · %2").arg(modelData.episodeTitle).arg(modelData.sceneTitle)
                                                : modelData.targetType === "visual_reference"
                                                  ? qsTr("待复核视觉参考：%1 · %2")
                                                        .arg(modelData.sceneTitle)
                                                        .arg(modelData.visualReferenceTitle)
                                              : modelData.targetType === "episode"
                                                ? qsTr("%1：已关联设定，但未定位到剧本段落，影响范围未能判定")
                                                      .arg(modelData.episodeTitle)
                                                : qsTr("其他未追踪资产或关联范围：当前未能判定")
                                        color: modelData.assessmentStatus === "located"
                                               ? accentColor : secondaryText
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }

                                    Text {
                                        visible: modelData.evidence.length > 0
                                        Layout.fillWidth: true
                                        objectName: "storyImpactEvidence_" + modelData.id
                                        text: qsTr("复核依据：%1").arg(modelData.evidence)
                                        textFormat: Text.PlainText
                                        color: secondaryText
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }

                                    Button {
                                        objectName: "openImpactScene_" + modelData.id
                                        visible: modelData.targetType === "scene"
                                        enabled: projectController.allScenes.some(item => item.id === modelData.sceneId && item.episodeId === modelData.episodeId)
                                        text: enabled ? qsTr("打开场次信息") : qsTr("原场次已移除")
                                        onClicked: window.openImpactScene(modelData.episodeId, modelData.sceneId)
                                    }

                                    Text {
                                        visible: modelData.reviewStatus === "intentional"
                                        Layout.fillWidth: true
                                        text: qsTr("已记录为有意例外：%1").arg(modelData.reason)
                                        color: accentColor
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }

                                    Text {
                                        visible: modelData.reviewStatus === "reviewed"
                                        Layout.fillWidth: true
                                        text: qsTr("已人工复核，保留当前内容。")
                                        color: accentColor
                                        font.pixelSize: 12
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        TextField {
                                            Accessible.name: qsTr("有意保留此处情节的理由")
                                            id: impactReasonField
                                            objectName: "storyImpactReason_" + modelData.id
                                            visible: modelData.assessmentStatus === "located"
                                                     && modelData.reviewStatus !== "reviewed"
                                            Layout.fillWidth: true
                                            placeholderText: qsTr("若这是有意的情节例外，请填写理由")
                                            text: modelData.reviewStatus === "intentional"
                                                  ? modelData.reason : ""
                                            selectByMouse: true
                                            enabled: modelData.reviewStatus !== "intentional"
                                        }
                                        Button {
                                            objectName: "storyImpactReviewButton_" + modelData.id
                                            visible: modelData.assessmentStatus === "located"
                                            enabled: modelData.reviewStatus === "intentional"
                                                     || impactReasonField.text.trim().length > 0
                                            text: modelData.reviewStatus === "intentional"
                                                  ? qsTr("撤销有意例外") : qsTr("记录有意例外")
                                            onClicked: projectController.setStoryImpactIntentional(
                                                           modelData.id,
                                                           modelData.reviewStatus !== "intentional",
                                                           impactReasonField.text)
                                        }
                                        Button {
                                            objectName: "storyImpactReviewedButton_" + modelData.id
                                            visible: modelData.assessmentStatus === "located"
                                                     && modelData.reviewStatus !== "intentional"
                                            enabled: modelData.reviewStatus === "reviewed" || modelData.targetType !== "scene"
                                                || (projectController.saveStatus === "saved" && projectController.allScenes.some(
                                                    item => item.id === modelData.sceneId && item.episodeId === modelData.episodeId))
                                            text: modelData.reviewStatus === "reviewed"
                                                  ? qsTr("撤销复核") : qsTr("标记已复核")
                                            onClicked: {
                                                if (modelData.targetType === "scene" && modelData.reviewStatus !== "reviewed")
                                                    window.openSceneReview(modelData.episodeId, modelData.id)
                                                else projectController.setStoryImpactReviewed(modelData.id, modelData.reviewStatus !== "reviewed")
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: projectController.storyImpacts.length === 0
                            text: qsTr("暂无已记录的内容变化影响。修改并保存后，相关线索会显示在这里。")
                            color: secondaryText
                            font.pixelSize: 12
                        }
                    }
                }

                Rectangle {
                    id: projectHistoryPanel
                    visible: projectController.hasOpenProject
                    Layout.fillWidth: true
                    implicitHeight: projectHistoryContent.implicitHeight + 36
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: projectHistoryContent
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 8

                        Text {
                            text: qsTr("作品修改历史")
                            color: primaryText
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }

                        Repeater {
                            model: projectController.projectHistory
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.createdAt + " · " + modelData.summary
                                    color: secondaryText
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                                Button {
                                    text: qsTr("查看快照")
                                    onClicked: {
                                        historyDialog.snapshotText = modelData.snapshot
                                        historyDialog.open()
                                    }
                                }
                            }
                        }

                        Text {
                            visible: projectController.projectHistory.length === 0
                            text: qsTr("尚无保存历史")
                            color: secondaryText
                            font.pixelSize: 12
                        }
                    }
                }

                Rectangle {
                    visible: projectController.hasOpenProject
                             && projectController.episodes.length > 0
                    Layout.fillWidth: true
                    implicitHeight: episodeHistoryContent.implicitHeight + 36
                    radius: 10
                    color: panelColor
                    border.color: borderColor

                    ColumnLayout {
                        id: episodeHistoryContent
                        anchors.fill: parent
                        anchors.margins: 18
                        spacing: 8

                        Text {
                            text: qsTr("当前内容单元修改历史 · ") + projectController.currentEpisodeTitle
                            color: primaryText
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }

                        Repeater {
                            model: projectController.episodeHistory
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.createdAt + " · " + modelData.summary
                                    color: secondaryText
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                                Button {
                                    text: qsTr("查看快照")
                                    onClicked: {
                                        historyDialog.snapshotText = modelData.snapshot
                                        historyDialog.open()
                                    }
                                }
                            }
                        }

                        Text {
                            visible: projectController.episodeHistory.length === 0
                            text: qsTr("尚无保存历史")
                            color: secondaryText
                            font.pixelSize: 12
                        }
                    }
                }

            }
        }
    }

    MediaTemporaryCleanupDialog { id: mediaTemporaryCleanupDialog; cleaner: mediaTemporaryCleanupController }
    AiServiceSettingsDialog {
        id: aiServiceSettingsDialog
        settingsController: aiSettingsController
    }

    FileDialog {
        id: scriptImportFileDialog
        objectName: "scriptImportFileDialog"
        title: qsTr("选择要导入的剧本文档")
        nameFilters: [qsTr("剧本文档 (*.docx *.pdf *.fountain *.fdx)")]
        onAccepted: {
            documentImportController.begin(selectedFile)
            scriptImportDialog.open()
        }
    }

    DocumentImportDialog {
        id: scriptImportDialog
        importer: documentImportController
        projects: window.projectControllerReference
        blockTypes: window.scriptBlockTypes
    }
    ImportDraftsDialog {
        id: importDraftsDialog
        importer: documentImportController
        onResumed: scriptImportDialog.open()
    }
    DocumentExportDialog {
        id: scriptExportDialog
        exporter: documentExportController
        projects: window.projectControllerReference
    }

    Component {
        id: aiGenerationDialogComponent
        AiGenerationDialog {
            generationController: aiGenerationController
            projectController: window.projectControllerReference
            settingsController: aiSettingsController
        }
    }
    Loader {
        id: aiGenerationDialogLoader
        active: projectController.hasOpenProject
        sourceComponent: aiGenerationDialogComponent
    }
}
