import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "Forge"

Dialog {
    id: dialog

    required property var generationController
    required property var projectController
    required property var settingsController

    objectName: "aiGenerationDialog"
    modal: true
    title: qsTr("AI 创作任务")
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1050, parent.width - 32)
    height: Math.min(760, parent.height - 32)
    focus: true
    footer: DialogButtonBox {
        Button { text: qsTr("关闭"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
        onRejected: dialog.close()
    }

    property string selectedTaskId: ""
    property string selectedOperation: "script_generate"
    property string selectedTargetType: "episode"
    property string selectedTargetId: ""
    property string selectedProfileId: ""
    property var bibleCandidateItems: []
    property string loadedBibleCandidateText: ""
    property var bibleUpdateCandidateItems: []
    property string loadedBibleUpdateCandidateTaskId: ""
    property string loadedBibleUpdateCandidateText: ""
    property bool bibleUpdateAlternativesActive: false
    property var storyCandidateFields: []
    property string loadedStoryCandidateText: ""
    property var scriptCandidateItems: []
    property string loadedScriptCandidateText: ""
    property string loadedScriptCandidateTaskId: ""
    property var projectScriptEpisodes: []
    property var projectScriptEpisodeRows: []
    property var batchRewriteBlocks: []
    property var batchRewriteRows: []
    property int selectedScriptCandidateIndex: 0
    property bool scriptCandidateSetActive: false
    property bool scriptPartialSelectionActive: false
    property bool scriptComparisonAvailable: false
    property bool scriptCandidatesAligned: false
    property var scriptSourceParagraphs: []
    property var scriptComparisonParagraphs: []
    property var scriptSceneRequirementItems: []
    property string loadedScriptAnalysisTaskId: ""
    property string loadedScriptAnalysisText: ""
    property bool scriptAnalysisReviewValid: false
    property string scriptAnalysisReviewError: ""
    property var scriptAnalysisFindings: []
    property var storyboardCandidateItems: []
    property string loadedStoryboardCandidateTaskId: ""
    property string loadedStoryboardCandidateText: ""

    readonly property color panelColor: Theme.panel
    readonly property color raisedColor: Theme.raised
    readonly property color borderColor: Theme.border
    readonly property color primaryText: Theme.text
    readonly property color secondaryText: Theme.secondary
    readonly property color accentColor: Theme.accent

    function textProfiles() {
        var result = []
        var profiles = settingsController.profiles
        for (var index = 0; index < profiles.length; ++index) {
            if (profiles[index].capability === "text")
                result.push(profiles[index])
        }
        return result
    }

    function targetOptions() {
        var result = []
        if (selectedOperation === "storyboard_generate") {
            result = projectController.aiStoryboardTargetOptions()
        } else if (selectedOperation === "bible_update_suggest") {
            for (var bibleIndex = 0; bibleIndex < projectController.bibleItems.length;
                 ++bibleIndex) {
                var bibleItem = projectController.bibleItems[bibleIndex]
                if (bibleItem.certaintyStatus === "immutable")
                    continue
                result.push({type: "bible_item", id: bibleItem.id,
                             label: qsTr("设定：") + bibleItem.name})
            }
        } else if (selectedOperation === "story_development"
                   || selectedOperation === "bible_suggest") {
            result.push({type: "project", id: projectController.currentProjectId,
                         label: qsTr("全剧故事发展")})
            for (var episodeIndex = 0; episodeIndex < projectController.episodes.length;
                 ++episodeIndex) {
                var episode = projectController.episodes[episodeIndex]
                result.push({type: "episode", id: episode.id,
                             label: qsTr("剧集：") + episode.title})
            }
        } else if (["script_rewrite", "script_compress", "script_expand",
                    "script_polish", "script_style_adjust"].indexOf(selectedOperation) >= 0) {
            result.push({type: "project", id: projectController.currentProjectId,
                         label: qsTr("全剧全部剧本：") + projectController.currentProjectName})
            for (var batchEpisodeIndex = 0;
                 batchEpisodeIndex < projectController.episodes.length;
                 ++batchEpisodeIndex) {
                var batchEpisode = projectController.episodes[batchEpisodeIndex]
                result.push({type: "episode", id: batchEpisode.id,
                             label: qsTr("整集剧本：") + batchEpisode.title})
            }
            for (var allSceneIndex = 0; allSceneIndex < projectController.allScenes.length;
                 ++allSceneIndex) {
                var allScene = projectController.allScenes[allSceneIndex]
                result.push({type: "scene", id: allScene.id,
                             label: qsTr("整场剧本：") + allScene.episodeTitle
                                    + " · " + allScene.title})
            }
            for (var rewriteBlockIndex = 0;
                 rewriteBlockIndex < projectController.scriptBlocks.length;
                 ++rewriteBlockIndex) {
                var rewriteBlock = projectController.scriptBlocks[rewriteBlockIndex]
                result.push({type: "script_block", id: rewriteBlock.id,
                             label: qsTr("段落：") + (rewriteBlock.text.length > 24
                                                    ? rewriteBlock.text.substring(0, 24) + "…"
                                                    : rewriteBlock.text || rewriteBlock.blockType)})
            }
        } else {
            if (selectedOperation === "script_analysis"
                    || selectedOperation === "script_generate"
                    || selectedOperation === "script_continue") {
                result.push({type: "project", id: projectController.currentProjectId,
                             label: selectedOperation === "script_analysis"
                                    ? qsTr("全剧分析：") + projectController.currentProjectName
                                    : selectedOperation === "script_continue"
                                      ? qsTr("全剧末尾续写：") + projectController.currentProjectName
                                      : qsTr("全剧剧本：") + projectController.currentProjectName})
            }
            result.push({type: "episode", id: projectController.currentEpisodeId,
                         label: qsTr("当前剧集：") + projectController.currentEpisodeTitle})
            for (var sceneIndex = 0; sceneIndex < projectController.scenes.length; ++sceneIndex) {
                var scene = projectController.scenes[sceneIndex]
                result.push({type: "scene", id: scene.id,
                             label: qsTr("场次：") + scene.title})
            }
            for (var blockIndex = 0; blockIndex < projectController.scriptBlocks.length;
                 ++blockIndex) {
                var block = projectController.scriptBlocks[blockIndex]
                result.push({type: "script_block", id: block.id,
                             label: qsTr("段落：") + (block.text.length > 24
                                                    ? block.text.substring(0, 24) + "…"
                                                    : block.text || block.blockType)})
            }
        }
        return result
    }

    function selectedProfile() {
        return profileForId(selectedProfileId)
    }

    function profileForId(profileId) {
        var profiles = textProfiles()
        for (var index = 0; index < profiles.length; ++index) {
            if (profiles[index].id === profileId)
                return profiles[index]
        }
        return ({})
    }

    function taskById(taskId) {
        var tasks = projectController.aiGenerationTasks
        for (var index = 0; index < tasks.length; ++index) {
            if (tasks[index].id === taskId)
                return tasks[index]
        }
        return {
            id: "",
            status: "",
            operation: "",
            targetTitle: "",
            serviceName: "",
            endpoint: "",
            model: "",
            networkScope: "",
            dataHandlingNote: "",
            systemInstruction: "",
            requestText: "",
            candidateText: "",
            errorMessage: ""
        }
    }

    function requestedCandidateCount(task) {
        try {
            var manifest = JSON.parse(task.contextManifestJson || "{}")
            return manifest.candidateCount === 3 ? 3 : 1
        } catch (error) {
            return 1
        }
    }

    function supportsScriptCandidates(operation) {
        return ["script_generate", "script_rewrite", "script_compress", "script_expand",
                "script_polish", "script_style_adjust"].indexOf(operation) >= 0
    }

    function supportsMultipleCandidates(operation) {
        return supportsScriptCandidates(operation) || operation === "bible_update_suggest"
    }

    function isStoryboardTask(task) {
        return task && task.operation === "storyboard_generate"
    }

    function loadStoryboardCandidateReview(task) {
        if (!isStoryboardTask(task)
                || (task.status !== "succeeded" && task.status !== "accepted"))
            return
        if (loadedStoryboardCandidateTaskId === task.id
                && loadedStoryboardCandidateText === task.candidateText)
            return
        loadedStoryboardCandidateTaskId = task.id
        loadedStoryboardCandidateText = task.candidateText || ""
        storyboardCandidateItems = []
        try {
            var candidate = JSON.parse(task.candidateText || "{}")
            if (candidate.format !== "sceneforge.storyboard-candidates.v1"
                    || !Array.isArray(candidate.shots))
                return
            storyboardCandidateItems = candidate.shots.map(function(item) {
                return {
                    sceneId: String(item.sceneId || ""),
                    targetShotId: String(item.targetShotId || ""),
                    title: String(item.title || ""),
                    description: String(item.description || ""),
                    design: Object.assign({}, item.design || {}),
                    sourceBlockIds: Array.isArray(item.sourceBlockIds)
                            ? item.sourceBlockIds.slice() : [],
                    selected: item.selected === true
                }
            })
        } catch (error) {
            storyboardCandidateItems = []
        }
    }

    function updateStoryboardCandidate(index, field, value) {
        var updated = storyboardCandidateItems.slice()
        if (index < 0 || index >= updated.length)
            return
        var item = Object.assign({}, updated[index])
        if (field.indexOf("design.") === 0) {
            var design = Object.assign({}, item.design)
            design[field.substring(7)] = value
            item.design = design
        } else if (field === "sourceBlockIds") {
            item.sourceBlockIds = value
        } else {
            item[field] = value
        }
        updated[index] = item
        storyboardCandidateItems = updated
    }

    function storyboardCandidateJson() {
        return JSON.stringify({format: "sceneforge.storyboard-candidates.v1",
                               shots: storyboardCandidateItems})
    }

    function storyboardSceneOptions(task) {
        var options = [{id: "", label: qsTr("不关联场次")}]
        try {
            var manifest = JSON.parse(task.contextManifestJson || "{}")
            var scenes = manifest.storyboardTargetSnapshot.scenes || []
            for (var index = 0; index < scenes.length; ++index) {
                options.push({id: scenes[index].id,
                              label: qsTr("场次 %1 · %2").arg(index + 1)
                                  .arg(scenes[index].title)})
            }
        } catch (error) {
        }
        return options
    }

    function storyboardSceneIndex(task, sceneId) {
        var options = storyboardSceneOptions(task)
        for (var index = 0; index < options.length; ++index) {
            if (options[index].id === sceneId)
                return index
        }
        return 0
    }

    function storyboardCandidateValid(task) {
        if (!isStoryboardTask(task) || storyboardCandidateItems.length < 1
                || storyboardCandidateItems.length > 50
                || (task.targetType === "shot" && storyboardCandidateItems.length !== 1)
                || storyboardCandidateItems.filter(function(item) {
                    return item.selected
                }).length === 0)
            return false
        try {
            var manifest = JSON.parse(task.contextManifestJson || "{}")
            var sceneIds = manifest.storyboardSceneIds || []
            var sourceIds = manifest.storyboardSourceBlockIds || []
            return storyboardCandidateItems.every(function(item) {
                return item.title.trim().length > 0
                        && item.title.length <= 120
                        && item.description.length <= 65536
                        && item.sourceBlockIds.every(function(id) {
                            return sourceIds.indexOf(id) >= 0
                        })
                        && (task.targetType === "shot"
                            ? item.targetShotId === task.targetId
                              && item.sceneId === (manifest.storyboardTargetSceneId || "")
                            : item.targetShotId === ""
                              && (item.sceneId === "" || sceneIds.indexOf(item.sceneId) >= 0)
                              && (task.targetType !== "scene" || item.sceneId === task.targetId))
            })
        } catch (error) {
            return false
        }
    }

    function isProjectScriptTask(task) {
        return task && task.operation === "script_generate"
                && task.targetType === "project"
    }

    function isBatchScriptRewriteTask(task) {
        return task && ["script_rewrite", "script_compress", "script_expand",
                        "script_polish", "script_style_adjust"].indexOf(task.operation) >= 0
                && task.targetType !== "script_block"
    }

    function isBatchScriptRewriteSelection() {
        return ["script_rewrite", "script_compress", "script_expand",
                "script_polish", "script_style_adjust"].indexOf(selectedOperation) >= 0
                && selectedTargetType !== "script_block"
    }

    function loadProjectScriptCandidate(candidateText) {
        projectScriptEpisodes = []
        projectScriptEpisodeRows = []
        try {
            var candidate = JSON.parse(candidateText || "{}")
            if (candidate.format !== "sceneforge.project-script.v1"
                    || !Array.isArray(candidate.episodes))
                return false
            if (!candidate.episodes.every(function(episode) {
                return episode && typeof episode.episodeId === "string"
                        && typeof episode.title === "string" && typeof episode.text === "string"
            }))
                return false
            projectScriptEpisodes = candidate.episodes.map(function(episode) {
                return {episodeId: episode.episodeId, title: episode.title, text: episode.text}
            })
            projectScriptEpisodeRows = projectScriptEpisodes.map(function(episode, index) {
                return {episodeIndex: index, title: episode.title, text: episode.text}
            })
            return true
        } catch (error) {
            return false
        }
    }

    function loadBatchRewriteCandidate(candidateText) {
        batchRewriteBlocks = []
        batchRewriteRows = []
        try {
            var candidate = JSON.parse(candidateText || "{}")
            if (candidate.format !== "sceneforge.script-block-rewrites.v1"
                    || !Array.isArray(candidate.blocks)
                    || !candidate.blocks.every(function(block) {
                        return block && typeof block.blockId === "string"
                                && typeof block.text === "string"
                    }))
                return false
            batchRewriteBlocks = candidate.blocks.map(function(block) {
                return {blockId: block.blockId, text: block.text}
            })
            batchRewriteRows = batchRewriteBlocks.map(function(block, index) {
                var target = targetScriptBlockAt(selectedTaskId, index)
                var choices = scriptCandidateItems.map(function(item, candidateIndex) {
                    var blocks = []
                    try {
                        var candidate = JSON.parse(item.text || "{}")
                        if (candidate.format === "sceneforge.script-block-rewrites.v1"
                                && Array.isArray(candidate.blocks))
                            blocks = candidate.blocks
                    } catch (error) {
                    }
                    var sourceBlock = blocks.filter(function(source) {
                        return source.blockId === block.blockId
                    })[0]
                    return {candidateIndex: candidateIndex,
                            label: qsTr("候选 %1").arg(candidateIndex + 1),
                            text: sourceBlock && typeof sourceBlock.text === "string"
                                  ? sourceBlock.text : ""}
                }).filter(function(choice) { return choice.text.length > 0 })
                var sourceIndex = -1
                for (var choiceIndex = 0; choiceIndex < choices.length; ++choiceIndex) {
                    if (choices[choiceIndex].candidateIndex === selectedScriptCandidateIndex
                            && choices[choiceIndex].text === block.text) {
                        sourceIndex = choices[choiceIndex].candidateIndex
                        break
                    }
                }
                if (sourceIndex < 0) {
                    for (var fallbackIndex = 0; fallbackIndex < choices.length; ++fallbackIndex) {
                        if (choices[fallbackIndex].text === block.text) {
                            sourceIndex = choices[fallbackIndex].candidateIndex
                            break
                        }
                    }
                }
                return {blockId: block.blockId,
                        title: target.title || qsTr("剧本段落 %1").arg(index + 1),
                        text: block.text,
                        choices: choices,
                        sourceIndex: sourceIndex}
            })
            return true
        } catch (error) {
            return false
        }
    }

    function targetScriptBlockAt(taskId, index) {
        var task = dialog.taskById(taskId)
        try {
            var manifest = JSON.parse(task.contextManifestJson || "{}")
            var targets = manifest.targetScriptBlocks || []
            if (index >= 0 && index < targets.length) {
                var target = targets[index]
                var location = String(target.episodeTitle || "")
                if (target.sceneTitle)
                    location += " · " + target.sceneTitle
                location += " · " + String(target.blockType || "")
                return {title: location}
            }
        } catch (error) {
        }
        return {title: ""}
    }

    function batchRewriteCandidateText() {
        return JSON.stringify({format: "sceneforge.script-block-rewrites.v1",
                               blocks: batchRewriteBlocks})
    }

    function batchRewriteCandidateValid(task) {
        var revision = draftValidationRevision
        if (!isBatchScriptRewriteTask(task) || batchRewriteBlocks.length === 0)
            return false
        try {
            var manifest = JSON.parse(task.contextManifestJson || "{}")
            var expected = manifest.targetScriptBlocks || []
            var current = projectController.aiContextSnapshot(
                        task.targetType, task.targetId, false, false, true)
            if (!current.valid)
                return false
            var currentManifest = JSON.parse(current.contextManifestJson || "{}")
            var now = currentManifest.targetScriptBlocks || []
            if (expected.length !== batchRewriteBlocks.length
                    || now.length !== expected.length)
                return false
            for (var index = 0; index < expected.length; ++index) {
                if (expected[index].blockId !== batchRewriteBlocks[index].blockId
                        || expected[index].blockId !== now[index].blockId
                        || expected[index].episodeId !== now[index].episodeId
                        || expected[index].sceneId !== now[index].sceneId
                        || expected[index].blockType !== now[index].blockType
                        || expected[index].sortOrder !== now[index].sortOrder
                        || expected[index].episodeTitle !== now[index].episodeTitle
                        || expected[index].sceneTitle !== now[index].sceneTitle
                        || expected[index].contentSha256 !== now[index].contentSha256
                        || !batchRewriteBlocks[index].text.trim()
                        || batchRewriteBlocks[index].text.length > 500000)
                    return false
            }
            return true
        } catch (error) {
            return false
        }
    }

    function updateBatchRewriteBlock(index, text) {
        var updated = batchRewriteBlocks.slice()
        updated[index] = Object.assign({}, updated[index], {text: text})
        batchRewriteBlocks = updated
        var rows = batchRewriteRows.slice()
        rows[index] = Object.assign({}, rows[index], {text: text, sourceIndex: -1})
        batchRewriteRows = rows
    }

    function updateBatchRewriteSource(blockId, sourceIndex) {
        var index = -1
        for (var blockIndex = 0; blockIndex < batchRewriteBlocks.length; ++blockIndex) {
            if (batchRewriteBlocks[blockIndex].blockId === blockId) {
                index = blockIndex
                break
            }
        }
        if (index < 0 || index >= batchRewriteRows.length)
            return
        var row = batchRewriteRows[index]
        var source = row.choices.filter(function(choice) {
            return choice.candidateIndex === sourceIndex
        })[0]
        if (!source)
            return
        var blocks = batchRewriteBlocks.slice()
        blocks[index] = Object.assign({}, blocks[index], {text: source.text})
        batchRewriteBlocks = blocks
        var rows = batchRewriteRows.slice()
        rows[index] = Object.assign({}, rows[index], {
            text: source.text,
            sourceIndex: sourceIndex
        })
        batchRewriteRows = rows
    }

    function projectScriptCandidateText() {
        return JSON.stringify({format: "sceneforge.project-script.v1",
                               episodes: projectScriptEpisodes})
    }

    function projectScriptCandidateValid(task) {
        if (!isProjectScriptTask(task) || projectScriptEpisodes.length === 0)
            return false
        try {
            var manifest = JSON.parse(task.contextManifestJson || "{}")
            var expected = manifest.targetEpisodes || []
            var current = projectController.episodes
            if (expected.length !== projectScriptEpisodes.length
                    || expected.length !== current.length)
                return false
            for (var index = 0; index < expected.length; ++index) {
                if (expected[index].episodeId !== projectScriptEpisodes[index].episodeId
                        || expected[index].title !== projectScriptEpisodes[index].title
                        || expected[index].episodeId !== current[index].id
                        || expected[index].title !== current[index].title
                        || projectScriptEpisodes[index].text.length > 500000
                        || !projectScriptEpisodes[index].text.trim())
                    return false
            }
            return true
        } catch (error) {
            return false
        }
    }

    function updateProjectScriptEpisode(index, text) {
        var updatedEpisodes = projectScriptEpisodes.slice()
        updatedEpisodes[index] = Object.assign({}, updatedEpisodes[index], {text: text})
        projectScriptEpisodes = updatedEpisodes
        var updatedCandidates = scriptCandidateItems.slice()
        if (selectedScriptCandidateIndex >= 0
                && selectedScriptCandidateIndex < updatedCandidates.length) {
            updatedCandidates[selectedScriptCandidateIndex] = {
                text: projectScriptCandidateText()
            }
            scriptCandidateItems = updatedCandidates
        }
    }

    function loadScriptCandidateReview(task) {
        if (!task || !supportsScriptCandidates(task.operation)
                || (task.status !== "succeeded" && task.status !== "accepted"))
            return
        if (loadedScriptCandidateTaskId !== task.id
                || loadedScriptCandidateText !== task.candidateText) {
            loadedScriptCandidateTaskId = task.id
            loadedScriptCandidateText = task.candidateText
            scriptCandidateItems = []
            selectedScriptCandidateIndex = 0
            scriptCandidateSetActive = false
            scriptPartialSelectionActive = false
            scriptComparisonAvailable = false
            scriptCandidatesAligned = false
            scriptSourceParagraphs = []
            scriptComparisonParagraphs = []
            scriptSceneRequirementItems = []
            projectScriptEpisodes = []
            batchRewriteBlocks = []
            batchRewriteRows = []
            if (dialog.isProjectScriptTask(task)) {
                scriptCandidateItems = [{text: task.candidateText || ""}]
                scriptCandidateSetActive = true
            }
            try {
                var parsed = JSON.parse(task.candidateText || "{}")
                if (dialog.isBatchScriptRewriteTask(task)) {
                    if (parsed.format === "sceneforge.script-candidates.v1"
                            && Array.isArray(parsed.items) && parsed.items.length > 0) {
                        scriptCandidateItems = parsed.items.map(function(item) {
                            return ({text: String(item)})
                        })
                        selectedScriptCandidateIndex = Math.max(0, Math.min(
                            scriptCandidateItems.length - 1,
                            Number(parsed.selectedIndex) || 0))
                        scriptCandidateSetActive = true
                    } else {
                        scriptCandidateItems = [{text: task.candidateText || ""}]
                        selectedScriptCandidateIndex = 0
                    }
                    dialog.loadBatchRewriteCandidate(
                        typeof parsed.acceptedText === "string"
                                && parsed.acceptedText.trim().length > 0
                                ? parsed.acceptedText
                                : scriptCandidateItems[selectedScriptCandidateIndex].text)
                } else if (dialog.isProjectScriptTask(task)) {
                    if (parsed.format === "sceneforge.script-candidates.v1"
                            && Array.isArray(parsed.items) && parsed.items.length > 0) {
                        scriptCandidateItems = parsed.items.map(function(item) {
                            return ({text: String(item)})
                        })
                        selectedScriptCandidateIndex = Math.max(0, Math.min(
                            scriptCandidateItems.length - 1,
                            Number(parsed.selectedIndex) || 0))
                    } else {
                        scriptCandidateItems = [{text: task.candidateText || ""}]
                        selectedScriptCandidateIndex = 0
                    }
                    scriptCandidateSetActive = true
                    dialog.loadProjectScriptCandidate(
                        scriptCandidateItems[selectedScriptCandidateIndex].text)
                } else if (parsed.format === "sceneforge.script-candidates.v1"
                        && Array.isArray(parsed.items) && parsed.items.length > 0) {
                    scriptCandidateItems = parsed.items.map(function(item) {
                        return ({text: String(item)})
                    })
                    selectedScriptCandidateIndex = Math.max(0, Math.min(
                        scriptCandidateItems.length - 1, Number(parsed.selectedIndex) || 0))
                    scriptCandidateSetActive = true
                    dialog.loadScriptSceneRequirementReview(task, parsed)
                    scriptPartialSelectionActive = typeof parsed.acceptedText === "string"
                                                   && parsed.acceptedText.trim().length > 0
                    dialog.buildScriptParagraphComparison(parsed.acceptedText || "")
                    if (!scriptComparisonAvailable)
                        scriptPartialSelectionActive = false
                }
            } catch (error) {
            }
            if (!scriptCandidateSetActive)
                scriptCandidateItems = [{text: task.candidateText || ""}]
        }
        if (selectedTaskId === task.id)
            candidateEditor.text = scriptPartialSelectionActive
                    ? dialog.mergedScriptText()
                    : scriptCandidateSetActive
                        ? scriptCandidateItems[selectedScriptCandidateIndex].text
                        : task.candidateText
    }

    function scriptCandidatesJson() {
        var result = {
            format: "sceneforge.script-candidates.v1",
            selectedIndex: selectedScriptCandidateIndex,
            items: scriptCandidateItems.map(function(item) { return item.text })
        }
        var task = dialog.taskById(selectedTaskId)
        if (dialog.isBatchScriptRewriteTask(task))
            result.acceptedText = batchRewriteCandidateText()
        else if (scriptPartialSelectionActive)
            result.acceptedText = dialog.mergedScriptText()
        if (task.operation === "script_generate" && task.targetType === "scene") {
            result.sceneChecklistCandidateIndex = selectedScriptCandidateIndex
            result.sceneChecklist = scriptSceneRequirementItems.map(function(item) {
                return ({key: item.key, status: item.status})
            })
        }
        return JSON.stringify(result)
    }

    function updateScriptCandidateText(index, text) {
        var updated = scriptCandidateItems.slice()
        updated[index] = Object.assign({}, updated[index], {text: text})
        scriptCandidateItems = updated
        dialog.buildScriptParagraphComparison("")
    }

    function requestSectionForSource(task, source) {
        var marker = "## " + String(source.title || "") + "\n"
        var start = String(task.requestText || "").indexOf(marker)
        if (start < 0)
            return ""
        start += marker.length
        var requestText = String(task.requestText || "")
        var endings = ["\n\n## ", "\n\n用户补充上下文：", "\n\n本次创作要求："]
        var end = requestText.length
        endings.forEach(function(ending) {
            var index = requestText.indexOf(ending, start)
            if (index >= 0 && index < end)
                end = index
        })
        return requestText.substring(start, end).trim()
    }

    function contextFieldLines(section, keys, labels) {
        var result = []
        var lines = String(section || "").split(/\r?\n/)
        for (var keyIndex = 0; keyIndex < keys.length; ++keyIndex) {
            var prefix = keys[keyIndex] + "："
            for (var lineIndex = 0; lineIndex < lines.length; ++lineIndex) {
                var line = lines[lineIndex].trim()
                if (line.indexOf(prefix) === 0 && line.substring(prefix.length).trim()) {
                    result.push(labels[keyIndex] + "：" + line.substring(prefix.length).trim())
                    break
                }
            }
        }
        return result
    }

    function scriptSceneRequirementDefinitions(task) {
        var manifest = {}
        try {
            manifest = JSON.parse(task.contextManifestJson || "{}")
        } catch (error) {
            manifest = {}
        }
        var sources = Array.isArray(manifest.sources) ? manifest.sources : []
        var characterGoals = []
        var characterConflicts = []
        var speechStyles = []
        var locationRules = []
        var storyConflicts = []
        for (var sourceIndex = 0; sourceIndex < sources.length; ++sourceIndex) {
            var source = sources[sourceIndex]
            var section = dialog.requestSectionForSource(task, source)
            if (!section)
                continue
            if (source.type === "bible_item") {
                var type = ""
                var lines = section.split(/\r?\n/)
                for (var lineIndex = 0; lineIndex < lines.length; ++lineIndex) {
                    if (lines[lineIndex].indexOf("类型：") === 0) {
                        type = lines[lineIndex].substring(3).trim()
                        break
                    }
                }
                if (type === "character") {
                    var goalDetails = dialog.contextFieldLines(
                                section, ["goal", "motivation"], ["目标", "动机"])
                    var conflictDetails = dialog.contextFieldLines(
                                section, ["conflict"], ["人物冲突"])
                    var speechDetails = dialog.contextFieldLines(
                                section, ["speechStyle"], ["说话方式"])
                    if (goalDetails.length > 0)
                        characterGoals.push(source.title + "：" + goalDetails.join("；"))
                    if (conflictDetails.length > 0)
                        characterConflicts.push(source.title + "：" + conflictDetails.join("；"))
                    if (speechDetails.length > 0)
                        speechStyles.push(source.title + "：" + speechDetails.join("；"))
                } else if (type === "location") {
                    var locationDetails = dialog.contextFieldLines(
                                section,
                                ["function", "timeConditions", "limitations", "visualFeatures"],
                                ["地点功能", "时间条件", "限制", "视觉特征"])
                    if (locationDetails.length > 0)
                        locationRules.push(source.title + "：" + locationDetails.join("；"))
                } else if (type === "story_rule") {
                    var ruleDetails = dialog.contextFieldLines(
                                section, ["rule", "consequence", "exceptions"],
                                ["规则", "违反后果", "例外"])
                    if (ruleDetails.length > 0)
                        locationRules.push(source.title + "：" + ruleDetails.join("；"))
                }
            } else if (source.type === "project_brief" || source.type === "episode_brief") {
                var briefConflict = dialog.contextFieldLines(
                            section, ["核心冲突"], ["核心冲突"])
                if (briefConflict.length > 0)
                    storyConflicts.push(source.title + "：" + briefConflict.join("；"))
            }
        }
        return [
            {key: "character_goal", label: qsTr("角色目标与动机"),
             details: characterGoals.length > 0 ? characterGoals.join("\n")
                     : qsTr("本次发送内容没有包含可核对的角色目标或动机。")},
            {key: "conflict", label: qsTr("人物与场景冲突"),
             details: storyConflicts.concat(characterConflicts).length > 0
                     ? storyConflicts.concat(characterConflicts).join("\n")
                     : qsTr("本次发送内容没有包含可核对的冲突设定。")},
            {key: "speech_style", label: qsTr("角色说话方式"),
             details: speechStyles.length > 0 ? speechStyles.join("\n")
                     : qsTr("本次发送内容没有包含角色说话方式。")},
            {key: "location_rules", label: qsTr("地点规则"),
             details: locationRules.length > 0 ? locationRules.join("\n")
                     : qsTr("本次发送内容没有包含地点或故事规则。")}
        ]
    }

    function loadScriptSceneRequirementReview(task, parsed) {
        if (!task || task.operation !== "script_generate" || task.targetType !== "scene") {
            scriptSceneRequirementItems = []
            return
        }
        var definitions = dialog.scriptSceneRequirementDefinitions(task)
        var saved = parsed.sceneChecklistCandidateIndex === selectedScriptCandidateIndex
                    && Array.isArray(parsed.sceneChecklist) ? parsed.sceneChecklist : []
        scriptSceneRequirementItems = definitions.map(function(definition) {
            var status = "pending"
            for (var savedIndex = 0; savedIndex < saved.length; ++savedIndex) {
                if (saved[savedIndex].key === definition.key
                        && ["satisfied", "needs_revision", "not_applicable"]
                               .indexOf(saved[savedIndex].status) >= 0) {
                    status = saved[savedIndex].status
                    break
                }
            }
            return Object.assign({}, definition, {status: status})
        })
    }

    function updateScriptSceneRequirement(index, status) {
        var updated = scriptSceneRequirementItems.slice()
        var item = Object.assign({}, updated[index], {status: status})
        updated[index] = item
        scriptSceneRequirementItems = updated
    }

    function resetScriptSceneRequirementStatuses() {
        scriptSceneRequirementItems = scriptSceneRequirementItems.map(function(item) {
            return Object.assign({}, item, {status: "pending"})
        })
    }

    function sceneGenerationChecklistRequired(task) {
        return task && task.operation === "script_generate" && task.targetType === "scene"
    }

    function sceneGenerationChecklistComplete() {
        return scriptSceneRequirementItems.length === 4
                && scriptSceneRequirementItems.every(function(item) {
                    return item.status === "satisfied" || item.status === "not_applicable"
                })
    }

    function splitScriptParagraphs(text) {
        return String(text || "").trim().split(/\r?\n(?:[ \t]*\r?\n)+/)
    }

    function scriptSourceOptions() {
        var options = []
        for (var candidateIndex = 0; candidateIndex < scriptSourceParagraphs.length;
             ++candidateIndex) {
            var paragraphs = scriptSourceParagraphs[candidateIndex]
            for (var paragraphIndex = 0; paragraphIndex < paragraphs.length;
                 ++paragraphIndex) {
                options.push({candidateIndex: candidateIndex,
                              paragraphIndex: paragraphIndex,
                              label: qsTr("候选 %1 · 段落 %2")
                                     .arg(candidateIndex + 1).arg(paragraphIndex + 1),
                              text: paragraphs[paragraphIndex]})
            }
        }
        return options
    }

    function sourceParagraphIndex(candidateIndex, paragraphIndex) {
        var options = dialog.scriptSourceOptions()
        for (var index = 0; index < options.length; ++index) {
            if (options[index].candidateIndex === candidateIndex
                    && options[index].paragraphIndex === paragraphIndex)
                return index
        }
        return -1
    }

    function useFullScriptSourceChoices(rows) {
        scriptCandidatesAligned = false
        var choices = dialog.scriptSourceOptions()
        return rows.map(function(row) {
            var updated = Object.assign({}, row)
            updated.choices = choices
            updated.selectedCandidateIndex = updated.sourceCandidateIndex >= 0
                                             ? dialog.sourceParagraphIndex(
                                                   updated.sourceCandidateIndex,
                                                   updated.sourceParagraphIndex)
                                             : -1
            return updated
        })
    }

    function buildScriptParagraphComparison(acceptedText) {
        scriptComparisonParagraphs = []
        scriptComparisonAvailable = scriptCandidateItems.length > 1
        if (!scriptComparisonAvailable)
            return

        var paragraphsByCandidate = scriptCandidateItems.map(function(candidate) {
            return dialog.splitScriptParagraphs(candidate.text)
        })
        scriptSourceParagraphs = paragraphsByCandidate
        var paragraphCount = paragraphsByCandidate[0].length
        scriptCandidatesAligned = true
        for (var candidateIndex = 0; candidateIndex < paragraphsByCandidate.length;
             ++candidateIndex) {
            if (paragraphsByCandidate[candidateIndex].some(function(value) {
                    return value.trim().length === 0
                })) {
                scriptComparisonAvailable = false
                return
            }
            if (paragraphsByCandidate[candidateIndex].length !== paragraphCount)
                scriptCandidatesAligned = false
        }

        var acceptedParagraphs = acceptedText.length > 0
                                 ? dialog.splitScriptParagraphs(acceptedText) : []
        if (acceptedParagraphs.length > 0
                && acceptedParagraphs.length !== paragraphCount)
            scriptCandidatesAligned = false
        var rows = []
        var rowCount = acceptedParagraphs.length > 0
                       ? acceptedParagraphs.length : paragraphCount
        for (var paragraphIndex = 0; paragraphIndex < rowCount; ++paragraphIndex) {
            var choices = []
            if (scriptCandidatesAligned) {
                for (var sourceIndex = 0; sourceIndex < paragraphsByCandidate.length;
                     ++sourceIndex) {
                    choices.push({candidateIndex: sourceIndex,
                                  paragraphIndex: paragraphIndex,
                                  text: paragraphsByCandidate[sourceIndex][paragraphIndex]})
                }
            } else {
                choices = dialog.scriptSourceOptions()
            }
            var currentText = acceptedParagraphs.length > 0
                             ? acceptedParagraphs[paragraphIndex]
                             : paragraphsByCandidate[selectedScriptCandidateIndex][paragraphIndex]
            var selectedSource = -1
            for (var choiceIndex = 0; choiceIndex < choices.length; ++choiceIndex) {
                if (choices[choiceIndex].text === currentText
                        && (acceptedParagraphs.length === 0
                            ? choices[choiceIndex].candidateIndex
                                  === selectedScriptCandidateIndex
                            : true)) {
                    selectedSource = choiceIndex
                    break
                }
            }
            rows.push({choices: choices, selectedCandidateIndex: selectedSource,
                       sourceCandidateIndex: acceptedParagraphs.length > 0
                                             ? -1 : selectedScriptCandidateIndex,
                       sourceParagraphIndex: acceptedParagraphs.length > 0
                                             ? -1 : paragraphIndex,
                       text: currentText})
        }
        scriptComparisonParagraphs = rows
    }

    function setScriptPartialSelection(enabled) {
        scriptPartialSelectionActive = enabled && scriptComparisonAvailable
        if (scriptPartialSelectionActive) {
            dialog.buildScriptParagraphComparison("")
        } else if (scriptCandidateItems.length > selectedScriptCandidateIndex) {
            candidateEditor.text = scriptCandidateItems[selectedScriptCandidateIndex].text
        }
    }

    function selectScriptParagraphCandidate(paragraphIndex, candidateIndex) {
        var updated = scriptComparisonParagraphs.slice()
        var row = Object.assign({}, updated[paragraphIndex])
        var choice = row.choices[candidateIndex]
        if (!choice)
            return
        row.selectedCandidateIndex = candidateIndex
        row.sourceCandidateIndex = choice.candidateIndex
        row.sourceParagraphIndex = choice.paragraphIndex
        row.text = choice.text
        updated[paragraphIndex] = row
        scriptComparisonParagraphs = updated
    }

    function updateScriptParagraphText(paragraphIndex, text) {
        var updated = scriptComparisonParagraphs.slice()
        var row = Object.assign({}, updated[paragraphIndex])
        row.selectedCandidateIndex = -1
        row.sourceCandidateIndex = -1
        row.sourceParagraphIndex = -1
        row.text = text
        updated[paragraphIndex] = row
        scriptComparisonParagraphs = updated
    }

    function addScriptParagraph(candidateIndex, paragraphIndex) {
        if (candidateIndex < 0 || candidateIndex >= scriptSourceParagraphs.length
                || paragraphIndex < 0
                || paragraphIndex >= scriptSourceParagraphs[candidateIndex].length)
            return
        var rows = scriptComparisonParagraphs.slice()
        rows.push({choices: dialog.scriptSourceOptions(),
                   selectedCandidateIndex: -1,
                   sourceCandidateIndex: candidateIndex,
                   sourceParagraphIndex: paragraphIndex,
                   text: scriptSourceParagraphs[candidateIndex][paragraphIndex]})
        scriptComparisonParagraphs = dialog.useFullScriptSourceChoices(rows)
    }

    function removeScriptParagraph(paragraphIndex) {
        var rows = scriptComparisonParagraphs.slice()
        if (rows.length <= 1 || paragraphIndex < 0 || paragraphIndex >= rows.length)
            return
        rows.splice(paragraphIndex, 1)
        scriptComparisonParagraphs = dialog.useFullScriptSourceChoices(rows)
    }

    function moveScriptParagraph(paragraphIndex, offset) {
        var rows = scriptComparisonParagraphs.slice()
        var targetIndex = paragraphIndex + offset
        if (paragraphIndex < 0 || paragraphIndex >= rows.length
                || targetIndex < 0 || targetIndex >= rows.length)
            return
        var row = rows[paragraphIndex]
        rows[paragraphIndex] = rows[targetIndex]
        rows[targetIndex] = row
        scriptComparisonParagraphs = dialog.useFullScriptSourceChoices(rows)
    }

    function splitScriptParagraph(paragraphIndex) {
        var rows = scriptComparisonParagraphs.slice()
        if (paragraphIndex < 0 || paragraphIndex >= rows.length)
            return
        var row = Object.assign({}, rows[paragraphIndex])
        var parts = dialog.splitScriptParagraphs(row.text)
        if (parts.length < 2)
            return
        row.text = parts.shift()
        row.selectedCandidateIndex = -1
        row.sourceCandidateIndex = -1
        row.sourceParagraphIndex = -1
        var inserted = parts.map(function(text) {
            return ({choices: dialog.scriptSourceOptions(),
                     selectedCandidateIndex: -1,
                     sourceCandidateIndex: -1,
                     sourceParagraphIndex: -1,
                     text: text})
        })
        rows.splice.apply(rows, [paragraphIndex, 1, row].concat(inserted))
        scriptComparisonParagraphs = dialog.useFullScriptSourceChoices(rows)
    }

    function mergeScriptParagraphWithPrevious(paragraphIndex) {
        var rows = scriptComparisonParagraphs.slice()
        if (paragraphIndex <= 0 || paragraphIndex >= rows.length)
            return
        var previous = Object.assign({}, rows[paragraphIndex - 1])
        previous.text += "\n" + rows[paragraphIndex].text
        previous.selectedCandidateIndex = -1
        previous.sourceCandidateIndex = -1
        previous.sourceParagraphIndex = -1
        rows[paragraphIndex - 1] = previous
        rows.splice(paragraphIndex, 1)
        scriptComparisonParagraphs = dialog.useFullScriptSourceChoices(rows)
    }

    function mergedScriptText() {
        return scriptComparisonParagraphs.map(function(row) { return row.text })
                                             .join("\n\n")
    }

    function scriptCompositionValid() {
        return scriptComparisonParagraphs.length > 0
                && scriptComparisonParagraphs.every(function(row) {
                    return String(row.text || "").trim().length > 0
                })
    }

    function candidateTextToSave(task) {
        return task.operation === "bible_suggest" ? bibleCandidatesJson()
                : task.operation === "bible_update_suggest"
                  ? (bibleUpdateAlternativesActive ? bibleUpdateReviewStateJson()
                                                    : bibleUpdateCandidatesJson())
                : task.operation === "story_development" ? storyCandidatesJson()
                : dialog.isBatchScriptRewriteTask(task)
                  ? (scriptCandidateSetActive ? scriptCandidatesJson()
                                               : batchRewriteCandidateText())
                : dialog.isProjectScriptTask(task) ? scriptCandidatesJson()
                : scriptCandidateSetActive ? scriptCandidatesJson() : candidateEditor.text
    }

    function candidateTextForAcceptance(task) {
        return task.operation === "bible_update_suggest" ? bibleUpdateCandidatesJson()
                : candidateTextToSave(task)
    }

    function supportsIndependentScriptVersion(operation) {
        return ["script_generate", "script_continue", "script_rewrite",
                "script_compress", "script_expand", "script_polish",
                "script_style_adjust"].indexOf(operation) >= 0
    }

    function statusLabel(status) {
        var labels = {
            awaiting_confirmation: qsTr("待确认发送"),
            running: qsTr("生成中"),
            succeeded: qsTr("候选待处理"),
            failed: qsTr("失败"),
            cancelled: qsTr("已取消"),
            interrupted: qsTr("中断，结果未知"),
            accepted: qsTr("已采纳"),
            rejected: qsTr("已拒绝")
        }
        return labels[status] || status
    }

    function operationLabel(operation) {
        var labels = {
            story_development: qsTr("故事发展"),
            bible_suggest: qsTr("圣经设定建议"),
            bible_update_suggest: qsTr("修改既有设定"),
            script_generate: qsTr("剧本生成"),
            script_continue: qsTr("剧本续写"),
            script_rewrite: qsTr("剧本改写"),
            script_compress: qsTr("剧本压缩"),
            script_expand: qsTr("剧本扩写"),
            script_polish: qsTr("剧本润色"),
            script_style_adjust: qsTr("风格调整"),
            script_analysis: qsTr("剧本分析"),
            storyboard_generate: qsTr("分镜草案"),
            image_generate: qsTr("视觉参考图片生成")
        }
        return labels[operation] || operation
    }

    function scriptAnalysisSeverityLabel(severity) {
        var labels = {
            low: qsTr("低"),
            medium: qsTr("中"),
            high: qsTr("高")
        }
        return labels[severity] || severity
    }

    function scriptAnalysisCategoryLabel(category) {
        var labels = {
            theme: qsTr("题材与主题"),
            character_goal: qsTr("人物目标"),
            conflict: qsTr("核心冲突"),
            pacing: qsTr("节奏"),
            target_duration: qsTr("目标时长"),
            continuity: qsTr("连续性"),
            other: qsTr("其他")
        }
        return labels[category] || category
    }

    function bibleTypeOptions() {
        return [
            {key: "project_position", label: qsTr("作品定位")},
            {key: "story_rule", label: qsTr("故事规则")},
            {key: "era", label: qsTr("时代")},
            {key: "character", label: qsTr("角色")},
            {key: "location", label: qsTr("地点")},
            {key: "relationship", label: qsTr("人物关系")},
            {key: "prop", label: qsTr("道具")},
            {key: "visual_tone", label: qsTr("视觉基调")},
            {key: "continuity_fact", label: qsTr("连续性事实")},
            {key: "localization_term", label: qsTr("本地化词条")}
        ]
    }

    function bibleDetailFields(type) {
        var fields = {
            project_position: [
                {key: "corePromise", label: qsTr("核心承诺")},
                {key: "intendedAudience", label: qsTr("目标受众")},
                {key: "appeal", label: qsTr("主要看点")},
                {key: "overallTone", label: qsTr("整体基调")}
            ],
            story_rule: [
                {key: "rule", label: qsTr("规则")},
                {key: "consequence", label: qsTr("违反后果")},
                {key: "exceptions", label: qsTr("例外")}
            ],
            era: [
                {key: "timePeriod", label: qsTr("时间范围")},
                {key: "socialContext", label: qsTr("社会背景")},
                {key: "technologyLevel", label: qsTr("技术水平")}
            ],
            character: [
                {key: "identity", label: qsTr("身份")},
                {key: "goal", label: qsTr("目标")},
                {key: "motivation", label: qsTr("动机")},
                {key: "conflict", label: qsTr("冲突")},
                {key: "experience", label: qsTr("经历")},
                {key: "personality", label: qsTr("性格")},
                {key: "speechStyle", label: qsTr("说话方式")},
                {key: "appearance", label: qsTr("外观")},
                {key: "costume", label: qsTr("常用服装")},
                {key: "hairstyle", label: qsTr("发型")},
                {key: "ageAppearance", label: qsTr("年龄感")},
                {key: "bodyType", label: qsTr("体态")},
                {key: "signatureFeatures", label: qsTr("标志特征")},
                {key: "relationships", label: qsTr("关系")},
                {key: "growth", label: qsTr("成长变化")}
            ],
            location: [
                {key: "function", label: qsTr("地点功能")},
                {key: "timeConditions", label: qsTr("时间条件")},
                {key: "visualFeatures", label: qsTr("视觉特征")},
                {key: "availableProps", label: qsTr("可用道具")},
                {key: "limitations", label: qsTr("限制")}
            ],
            relationship: [
                {key: "parties", label: qsTr("关系双方")},
                {key: "relationshipType", label: qsTr("关系类型")},
                {key: "history", label: qsTr("关系经历")},
                {key: "tension", label: qsTr("关系冲突")},
                {key: "change", label: qsTr("变化")}
            ],
            prop: [
                {key: "function", label: qsTr("用途")},
                {key: "appearance", label: qsTr("外观")},
                {key: "owner", label: qsTr("持有人")},
                {key: "constraints", label: qsTr("限制")}
            ],
            visual_tone: [
                {key: "palette", label: qsTr("色彩")},
                {key: "style", label: qsTr("风格")},
                {key: "lighting", label: qsTr("光线")},
                {key: "camera", label: qsTr("摄影")},
                {key: "references", label: qsTr("参考方向")}
            ],
            continuity_fact: [
                {key: "fact", label: qsTr("事实")},
                {key: "scope", label: qsTr("适用范围")},
                {key: "verification", label: qsTr("核验方式")},
                {key: "relatedItems", label: qsTr("关联条目")}
            ],
            localization_term: [
                {key: "sourceLanguage", label: qsTr("原文语言")},
                {key: "targetLanguage", label: qsTr("目标语言")},
                {key: "translatedTerm", label: qsTr("建议译名")},
                {key: "tone", label: qsTr("语气／用法")},
                {key: "usageNotes", label: qsTr("语境备注")}
            ]
        }
        return fields[type] || []
    }

    function loadBibleCandidateReview(task) {
        if (!task || task.operation !== "bible_suggest"
                || task.status !== "succeeded"
                || loadedBibleCandidateText === task.candidateText)
            return
        loadedBibleCandidateText = task.candidateText
        try {
            var parsed = JSON.parse(task.candidateText || "{}")
            bibleCandidateItems = Array.isArray(parsed.items)
                                  ? parsed.items.map(function(item) {
                                        return {
                                            selected: item.selected !== false,
                                            type: item.type || "character",
                                            name: item.name || "",
                                            description: item.description || "",
                                            certaintyStatus: item.certaintyStatus || "provisional",
                                            details: item.details || {}
                                        }
                                    }) : []
        } catch (error) {
            bibleCandidateItems = []
        }
    }

    function updateBibleCandidate(index, field, value) {
        var updated = bibleCandidateItems.slice()
        var item = Object.assign({}, updated[index])
        item[field] = value
        if (field === "type") {
            var validFields = bibleDetailFields(value)
            var validDetails = {}
            for (var detailIndex = 0; detailIndex < validFields.length; ++detailIndex) {
                var detailKey = validFields[detailIndex].key
                if (Object.prototype.hasOwnProperty.call(item.details, detailKey))
                    validDetails[detailKey] = item.details[detailKey]
            }
            item.details = validDetails
        }
        updated[index] = item
        bibleCandidateItems = updated
    }

    function updateBibleCandidateDetail(index, field, value) {
        var updated = bibleCandidateItems.slice()
        var item = Object.assign({}, updated[index])
        item.details = Object.assign({}, item.details)
        item.details[field] = value
        updated[index] = item
        bibleCandidateItems = updated
    }

    function bibleCandidatesJson() {
        return JSON.stringify({items: bibleCandidateItems})
    }

    function bibleUpdateReviewItem(rawItem, original, task, candidateIndex, selected, rawText) {
        var fields = []
        var savedSelection = Array.isArray(rawItem.selectedFields)
                           ? rawItem.selectedFields : null
        function isSelected(key) {
            return savedSelection === null || savedSelection.indexOf(key) >= 0
        }
        if (typeof rawItem.name === "string") {
            fields.push({key: "name", label: qsTr("名称"),
                         original: original.name || "", value: rawItem.name,
                         selected: isSelected("name")})
        }
        if (typeof rawItem.description === "string") {
            fields.push({key: "description", label: qsTr("说明"),
                         original: original.description || "",
                         value: rawItem.description,
                         selected: isSelected("description")})
        }
        var detailDefinitions = dialog.bibleDetailFields(original.type || "")
        var rawDetails = rawItem.details || ({})
        Object.keys(rawDetails).forEach(function(key) {
            var label = key
            for (var index = 0; index < detailDefinitions.length; ++index) {
                if (detailDefinitions[index].key === key) {
                    label = detailDefinitions[index].label
                    break
                }
            }
            var oldDetails = original.details || ({})
            fields.push({key: "details." + key, detailKey: key,
                         label: label, original: oldDetails[key] || "",
                         value: String(rawDetails[key]),
                         selected: isSelected("details." + key)})
        })
        return {targetId: task.targetId, candidateIndex: candidateIndex,
                selected: selected, fields: fields, valid: fields.length > 0,
                rawText: rawText || ""}
    }

    function loadBibleUpdateCandidateReview(task) {
        if (!task || task.operation !== "bible_update_suggest"
                || (task.status !== "succeeded" && task.status !== "accepted")
                || (loadedBibleUpdateCandidateTaskId === task.id
                    && loadedBibleUpdateCandidateText === task.candidateText))
            return
        loadedBibleUpdateCandidateTaskId = task.id
        loadedBibleUpdateCandidateText = task.candidateText
        bibleUpdateAlternativesActive = false
        bibleUpdateCandidateItems = []
        try {
            var parsed = JSON.parse(task.candidateText || "{}")
            var manifest = JSON.parse(task.contextManifestJson || "{}")
            var original = manifest.targetBibleItemSnapshot || ({})
            if (parsed.format === "sceneforge.bible-update-candidates.v1"
                    && Array.isArray(parsed.candidates)) {
                bibleUpdateAlternativesActive = true
                var selectedIndex = Number(parsed.selectedIndex) || 0
                bibleUpdateCandidateItems = parsed.candidates.map(function(rawText, index) {
                    try {
                        var alternative = JSON.parse(String(rawText))
                        var alternativeItems = Array.isArray(alternative.items)
                                               ? alternative.items : []
                        return dialog.bibleUpdateReviewItem(
                                    alternativeItems.length > 0 ? alternativeItems[0] : {},
                                    original, task, index,
                                    index === selectedIndex && alternativeItems.length > 0,
                                    String(rawText))
                    } catch (error) {
                        return dialog.bibleUpdateReviewItem({}, original, task, index,
                                                            false, String(rawText))
                    }
                })
            } else {
                var rawItems = Array.isArray(parsed.items) ? parsed.items : []
                bibleUpdateCandidateItems = rawItems.map(function(rawItem, index) {
                    return dialog.bibleUpdateReviewItem(rawItem, original, task, index,
                                                        rawItem.selected !== false, "")
                })
            }
        } catch (error) {
            bibleUpdateCandidateItems = []
        }
    }

    function updateBibleUpdateCandidate(index, field, value) {
        var updated = bibleUpdateCandidateItems.slice()
        if (bibleUpdateAlternativesActive && field === "selected" && value) {
            for (var selectedIndex = 0; selectedIndex < updated.length; ++selectedIndex) {
                updated[selectedIndex] = Object.assign({}, updated[selectedIndex], {
                    selected: selectedIndex === index
                })
            }
            bibleUpdateCandidateItems = updated
            return
        }
        var candidate = Object.assign({}, updated[index])
        candidate[field] = value
        updated[index] = candidate
        bibleUpdateCandidateItems = updated
    }

    function updateBibleUpdateField(index, fieldIndex, field, value) {
        var updated = bibleUpdateCandidateItems.slice()
        var candidate = Object.assign({}, updated[index])
        var fields = candidate.fields.slice()
        var item = Object.assign({}, fields[fieldIndex])
        item[field] = value
        fields[fieldIndex] = item
        candidate.fields = fields
        updated[index] = candidate
        bibleUpdateCandidateItems = updated
    }

    function bibleUpdateCandidatesJson() {
        var candidates = bibleUpdateCandidateItems
        if (bibleUpdateAlternativesActive)
            candidates = bibleUpdateCandidateItems.filter(function(candidate) {
                return candidate.selected
            })
        return JSON.stringify({items: candidates.map(function(candidate) {
            var item = {targetId: candidate.targetId, selected: candidate.selected,
                        selectedFields: [], details: {}}
            candidate.fields.forEach(function(field) {
                if (field.key === "name")
                    item.name = field.value
                else if (field.key === "description")
                    item.description = field.value
                else
                    item.details[field.detailKey] = field.value
                if (field.selected)
                    item.selectedFields.push(field.key)
            })
            if (Object.keys(item.details).length === 0)
                delete item.details
            return item
        })})
    }

    function bibleUpdateReviewStateJson() {
        var selectedIndex = -1
        var alternatives = bibleUpdateCandidateItems.map(function(candidate, index) {
            if (candidate.selected)
                selectedIndex = index
            if (!candidate.valid)
                return candidate.rawText
            var item = {selectedFields: [], details: {}}
            candidate.fields.forEach(function(field) {
                if (field.key === "name")
                    item.name = field.value
                else if (field.key === "description")
                    item.description = field.value
                else
                    item.details[field.detailKey] = field.value
                if (field.selected)
                    item.selectedFields.push(field.key)
            })
            if (Object.keys(item.details).length === 0)
                delete item.details
            return JSON.stringify({items: [item]})
        })
        return JSON.stringify({format: "sceneforge.bible-update-candidates.v1",
                               selectedIndex: selectedIndex,
                               candidates: alternatives})
    }

    function bibleUpdateSelectionValid() {
        var selectedCandidates = bibleUpdateCandidateItems.filter(function(candidate) {
            return candidate.selected
        })
        if (selectedCandidates.length === 0
                || (bibleUpdateAlternativesActive && selectedCandidates.length !== 1))
            return false
        var selectedFields = []
        for (var candidateIndex = 0; candidateIndex < selectedCandidates.length;
             ++candidateIndex) {
            var candidate = selectedCandidates[candidateIndex]
            if (!candidate.valid)
                return false
            var fields = candidate.fields.filter(function(field) { return field.selected })
            if (fields.length === 0)
                return false
            for (var fieldIndex = 0; fieldIndex < fields.length; ++fieldIndex) {
                if (selectedFields.indexOf(fields[fieldIndex].key) >= 0)
                    return false
                selectedFields.push(fields[fieldIndex].key)
            }
        }
        return true
    }

    function loadStoryCandidateReview(task) {
        if (!task || task.operation !== "story_development"
                || task.status !== "succeeded"
                || loadedStoryCandidateText === task.candidateText)
            return
        loadedStoryCandidateText = task.candidateText
        var definitions = [
            {key: "theme", label: qsTr("主题")},
            {key: "storySynopsis", label: qsTr("故事梗概")},
            {key: "centralConflict", label: qsTr("核心冲突")},
            {key: "characterRelationships", label: qsTr("人物关系")},
            {key: "endingDirection", label: qsTr("结局方向")},
            {key: "episodeOutline", label: qsTr("分集大纲")},
            {key: "sceneOutline", label: qsTr("场次大纲")}
        ]
        try {
            var parsed = JSON.parse(task.candidateText || "{}")
            var values = parsed.values || parsed
            storyCandidateFields = definitions.filter(function(field) {
                return typeof values[field.key] === "string" && values[field.key].trim().length > 0
            }).map(function(field) {
                return {
                    key: field.key,
                    label: field.label,
                    value: values[field.key],
                    selected: Array.isArray(parsed.selected)
                              ? parsed.selected.indexOf(field.key) >= 0 : true
                }
            })
        } catch (error) {
            storyCandidateFields = []
        }
    }

    function updateStoryCandidate(index, field, value) {
        var updated = storyCandidateFields.slice()
        var item = Object.assign({}, updated[index])
        item[field] = value
        updated[index] = item
        storyCandidateFields = updated
    }

    function storyCandidatesJson() {
        var values = {}
        var selected = []
        for (var index = 0; index < storyCandidateFields.length; ++index) {
            var field = storyCandidateFields[index]
            values[field.key] = field.value
            if (field.selected)
                selected.push(field.key)
        }
        return JSON.stringify({values: values, selected: selected})
    }

    function showTask(taskId) {
        selectedTaskId = taskId
        var task = taskById(taskId)
        if (task.status === "awaiting_confirmation") {
            requestPreview.text = task.requestText
            systemPreview.text = task.systemInstruction
        } else if (task.status === "succeeded") {
            loadBibleCandidateReview(task)
            loadBibleUpdateCandidateReview(task)
            loadStoryCandidateReview(task)
            loadScriptCandidateReview(task)
            loadScriptAnalysisReview(task)
            loadStoryboardCandidateReview(task)
            if (!supportsScriptCandidates(task.operation)
                    && task.operation !== "bible_update_suggest")
                candidateEditor.text = task.candidateText
        } else if (task.status === "accepted") {
            loadScriptCandidateReview(task)
            loadStoryboardCandidateReview(task)
        }
    }

    function loadScriptAnalysisReview(task) {
        if (!task || task.operation !== "script_analysis"
                || (task.status !== "succeeded" && task.status !== "accepted"))
            return
        if (loadedScriptAnalysisTaskId === task.id
                && loadedScriptAnalysisText === task.candidateText)
            return

        loadedScriptAnalysisTaskId = task.id
        loadedScriptAnalysisText = task.candidateText
        scriptAnalysisReviewValid = false
        scriptAnalysisReviewError = ""
        scriptAnalysisFindings = []
        try {
            var parsed = JSON.parse(task.candidateText || "{}")
            if (parsed.format !== "sceneforge.script-analysis.v1"
                    || !Array.isArray(parsed.findings)) {
                scriptAnalysisReviewError = qsTr("结果不是可识别的结构化分析；请复核原始结果。")
                return
            }
            var manifest = JSON.parse(task.contextManifestJson || "{}")
            var availableSources = Array.isArray(manifest.sources) ? manifest.sources : []
            var categorySchemaVersion = Number(manifest.analysisCategoryVersion || 0)
            var findings = []
            for (var findingIndex = 0; findingIndex < parsed.findings.length;
                 ++findingIndex) {
                var finding = parsed.findings[findingIndex]
                if (!finding || typeof finding !== "object") {
                    scriptAnalysisReviewError = qsTr("分析结果包含无效条目；原始结果仍保留。")
                    return
                }
                var source = null
                for (var sourceIndex = 0; sourceIndex < availableSources.length;
                     ++sourceIndex) {
                    if (availableSources[sourceIndex].type === "script_block"
                            && availableSources[sourceIndex].id === finding.sourceId) {
                        source = availableSources[sourceIndex]
                        break
                    }
                }
                var quote = String(finding.quote || "").trim()
                var severity = String(finding.severity || "")
                var category = String(finding.category || "")
                var knownCategories = ["theme", "character_goal", "conflict", "pacing",
                                       "target_duration", "continuity", "other"]
                var sourceText = source === null
                                 ? "" : dialog.requestSectionForSource(task, source)
                if (source === null || quote.length === 0
                        || sourceText.indexOf(quote) < 0
                        || category.length === 0
                        || (categorySchemaVersion >= 1
                            && knownCategories.indexOf(category) < 0)
                        || ["low", "medium", "high"].indexOf(severity) < 0
                        || String(finding.observation || "").trim().length === 0
                        || String(finding.reason || "").trim().length === 0
                        || String(finding.suggestion || "").trim().length === 0) {
                    scriptAnalysisReviewError = qsTr("分析结果含有无法核对的位置或内容；原始结果仍保留。")
                    return
                }
                findings.push({sourceId: source.id, sourceTitle: source.title,
                               quote: quote, category: category,
                               severity: severity,
                               observation: String(finding.observation).trim(),
                               reason: String(finding.reason).trim(),
                               suggestion: String(finding.suggestion).trim()})
            }
            scriptAnalysisFindings = findings
            scriptAnalysisReviewValid = true
        } catch (error) {
            scriptAnalysisReviewError = qsTr("无法解析结构化分析结果；原始结果仍保留。")
        }
    }

    function loadDefaultSelections() {
        var profiles = textProfiles()
        selectedProfileId = settingsController.defaultTextServiceId
        if (selectedProfile().id === "" && profiles.length > 0)
            selectedProfileId = profiles[0].id
        profileBox.currentIndex = 0
        for (var profileIndex = 0; profileIndex < profiles.length; ++profileIndex) {
            if (profiles[profileIndex].id === selectedProfileId) {
                profileBox.currentIndex = profileIndex
                break
            }
        }
        selectedOperation = "script_generate"
        operationBox.currentIndex = 3
        targetBox.currentIndex = 0
        selectedTargetType = "episode"
        selectedTargetId = projectController.currentEpisodeId
        includeBrief.checked = true
        includeBible.checked = true
        includeScript.checked = true
        additionalContext.clear()
        additionalInstruction.clear()
        selectedTaskId = generationController.preparedTaskId
    }

    onOpened: {
        loadDefaultSelections()
        operationBox.forceActiveFocus(Qt.PopupFocusReason)
    }

    Connections {
        target: dialog.contentItem.Window.window
        function onActiveFocusItemChanged() {
            focusRevealTimer.restart()
        }
    }
    Timer {
        id: focusRevealTimer
        interval: 16
        onTriggered: if (dialog.opened)
            FocusNavigation.reveal(dialog.contentItem.Window.window.activeFocusItem)
    }

    contentItem: ScrollView {
        id: dialogScroll
        objectName: "aiGenerationScroll"
        clip: true
        contentWidth: availableWidth
        contentHeight: taskColumns.height
        onContentHeightChanged: focusRevealTimer.restart()
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        RowLayout {
        id: taskColumns
        width: dialogScroll.availableWidth
        // Keep the complete form reachable while allowing the outer scroll view
        // to reveal the lower controls on compact windows.
        height: Math.max(500, implicitHeight)
        spacing: 16

        ColumnLayout {
            Layout.preferredWidth: 320
            Layout.maximumWidth: 344
            Layout.fillHeight: true
            spacing: 10

            Text {
                text: qsTr("准备任务")
                color: dialog.primaryText
                font.pixelSize: 17
                font.weight: Font.DemiBold
            }

            Label { text: qsTr("创作操作"); color: dialog.secondaryText }
            ComboBox {
                Accessible.name: qsTr("AI 创作操作")
                id: operationBox
                objectName: "aiGenerationOperation"
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "value"
                model: [
                    {label: qsTr("故事发展建议"), value: "story_development"},
                    {label: qsTr("创作圣经设定建议"), value: "bible_suggest"},
                    {label: qsTr("修改既有创作圣经设定"), value: "bible_update_suggest"},
                    {label: qsTr("生成剧本"), value: "script_generate"},
                    {label: qsTr("续写剧本"), value: "script_continue"},
                    {label: qsTr("改写段落"), value: "script_rewrite"},
                    {label: qsTr("压缩段落"), value: "script_compress"},
                    {label: qsTr("扩写段落"), value: "script_expand"},
                    {label: qsTr("润色段落"), value: "script_polish"},
                    {label: qsTr("调整段落风格"), value: "script_style_adjust"},
                    {label: qsTr("分析并提出建议"), value: "script_analysis"},
                    {label: qsTr("生成/重写分镜草案"), value: "storyboard_generate"}
                ]
                onActivated: {
                    dialog.selectedOperation = currentValue
                    var options = dialog.targetOptions()
                    var targetIndex = 0
                    if (currentValue === "script_rewrite"
                            || currentValue === "script_compress"
                            || currentValue === "script_expand"
                            || currentValue === "script_polish"
                            || currentValue === "script_style_adjust") {
                        for (var index = 0; index < options.length; ++index) {
                            if (options[index].type === "script_block") {
                                targetIndex = index
                                break
                            }
                        }
                    }
                    targetBox.currentIndex = targetIndex
                    dialog.selectedTargetType = options.length > 0
                                               ? options[targetIndex].type : ""
                    dialog.selectedTargetId = options.length > 0
                                             ? options[targetIndex].id : ""
                    includeScript.checked = currentValue !== "story_development"
                                               && currentValue !== "bible_suggest"
                                               && currentValue !== "bible_update_suggest"
                    includeBrief.checked = true
                    includeBible.checked = true
                }
            }

            Label { text: qsTr("目标对象"); color: dialog.secondaryText }
            ComboBox {
                Accessible.name: qsTr("本次创作目标")
                id: targetBox
                objectName: "aiGenerationTarget"
                Layout.fillWidth: true
                textRole: "label"
                model: dialog.targetOptions()
                enabled: dialog.targetOptions().length > 0
                onActivated: {
                    var target = model[currentIndex]
                    dialog.selectedTargetType = target.type
                    dialog.selectedTargetId = target.id
                    if (dialog.isBatchScriptRewriteSelection())
                        includeScript.checked = true
                }
            }
            Text {
                Layout.fillWidth: true
                visible: dialog.selectedOperation === "bible_update_suggest"
                         && dialog.targetOptions().length === 0
                text: qsTr("没有可修改的创作圣经条目。禁止改变的条目不能由 AI 修改。")
                color: dialog.secondaryText
                wrapMode: Text.WordWrap
            }

            Label { text: qsTr("本次使用的文本服务"); color: dialog.secondaryText }
            ComboBox {
                Accessible.name: qsTr("本次文本服务")
                id: profileBox
                objectName: "aiGenerationProfile"
                displayText: count === 0 ? qsTr("请先配置文本服务") : currentText
                Layout.fillWidth: true
                textRole: "name"
                valueRole: "id"
                model: dialog.textProfiles()
                onActivated: dialog.selectedProfileId = currentValue
            }

            Text {
                Layout.fillWidth: true
                text: dialog.selectedProfile().id
                      ? dialog.selectedProfile().endpoint + " · "
                        + dialog.selectedProfile().model
                      : qsTr("还没有配置文本服务")
                color: dialog.secondaryText
                font.pixelSize: 12
                wrapMode: Text.WrapAnywhere
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: dialog.borderColor }

            Text {
                text: qsTr("选择发送上下文")
                color: dialog.primaryText
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }

            CheckBox {
                id: includeBrief
                objectName: "aiIncludeBriefContext"
                text: qsTr("作品与剧集简报")
            }
            CheckBox {
                id: includeBible
                objectName: "aiIncludeBibleContext"
                text: qsTr("当前目标相关的创作圣经")
            }
            CheckBox {
                id: includeScript
                text: qsTr("关联剧本内容")
                enabled: !dialog.isBatchScriptRewriteSelection()
                onCheckedChanged: {
                    if (dialog.isBatchScriptRewriteSelection() && !checked)
                        checked = true
                }
            }
            Text {
                Layout.fillWidth: true
                visible: dialog.selectedOperation === "script_analysis"
                text: qsTr("分析建议默认参考简报、相关设定和剧本；可取消不希望发送的资料，发送前会显示完整内容。")
                color: dialog.secondaryText
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            Label { text: qsTr("补充遗漏的背景资料"); color: dialog.secondaryText }
            TextArea {
                Accessible.name: qsTr("补充的背景资料，将纳入发送预览")
                Keys.priority: Keys.BeforeItem
                Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                id: additionalContext
                objectName: "aiGenerationAdditionalContext"
                Layout.fillWidth: true
                Layout.preferredHeight: 84
                placeholderText: qsTr("可粘贴未收录在作品资料中的人物、场景或背景内容；此文字会显示在发送预览中。")
                wrapMode: TextEdit.Wrap
                selectByMouse: true
            }

            Label {
                text: qsTr("生成候选数量")
                color: dialog.secondaryText
                visible: dialog.supportsMultipleCandidates(dialog.selectedOperation)
            }
            ComboBox {
                Accessible.name: qsTr("生成候选数量")
                id: scriptCandidateCountBox
                objectName: "aiCandidateCount"
                Layout.fillWidth: true
                visible: dialog.supportsMultipleCandidates(dialog.selectedOperation)
                textRole: "label"
                valueRole: "value"
                model: [
                    {label: qsTr("1 个版本"), value: 1},
                    {label: qsTr("3 个版本"), value: 3}
                ]
            }

            Text {
                Layout.fillWidth: true
                visible: dialog.selectedOperation === "bible_update_suggest"
                text: qsTr("多个设定方案可切换比较；采纳时选择一个方案，并逐字段确认要应用的修改。")
                color: dialog.secondaryText
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            Text {
                Layout.fillWidth: true
                text: qsTr("发送前可以逐字查看和编辑完整请求。未勾选的资料不会加入上下文；分析结果不会自动改写正式内容。")
                color: dialog.secondaryText
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            Label { text: qsTr("本次创作要求"); color: dialog.secondaryText }
            TextArea {
                Accessible.name: qsTr("本次生成要求")
                Keys.priority: Keys.BeforeItem
                Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                id: additionalInstruction
                objectName: "aiGenerationInstruction"
                Layout.fillWidth: true
                Layout.preferredHeight: 115
                placeholderText: qsTr("补充这次想生成、续写或改写什么；可以暂时留空。")
                wrapMode: TextEdit.Wrap
                selectByMouse: true
            }

            Button {
                objectName: "prepareAiGenerationButton"
                Layout.fillWidth: true
                text: qsTr("生成发送预览")
                primaryAction: true
                enabled: projectController.hasOpenProject
                         && dialog.selectedProfileId.length > 0
                         && dialog.targetOptions().length > 0
                         && dialog.selectedTargetId.length > 0
                onClicked: {
                    var taskId = generationController.prepareTask(
                                 dialog.selectedOperation,
                                 dialog.selectedTargetType,
                                 dialog.selectedTargetId,
                                 dialog.selectedProfileId,
                                 includeBrief.checked,
                                 includeBible.checked,
                                 includeScript.checked || dialog.isBatchScriptRewriteSelection(),
                                 additionalInstruction.text,
                                 dialog.supportsMultipleCandidates(dialog.selectedOperation)
                                     ? scriptCandidateCountBox.currentValue : 1,
                                 additionalContext.text)
                    if (taskId.length > 0)
                        dialog.showTask(taskId)
                }
            }

            Text {
                Layout.fillWidth: true
                visible: generationController.errorMessage.length > 0
                text: generationController.errorMessage
                color: Theme.error
                wrapMode: Text.WordWrap
            }
            Text {
                Layout.fillWidth: true
                visible: generationController.statusMessage.length > 0
                text: generationController.statusMessage
                color: dialog.secondaryText
                wrapMode: Text.WordWrap
            }
        }

        Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: dialog.borderColor }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10

            Text {
                text: qsTr("任务记录与候选")
                color: dialog.primaryText
                font.pixelSize: 17
                font.weight: Font.DemiBold
            }

            ListView {
                id: taskList
                Label {
                    visible: taskList.count === 0
                    width: parent.width
                    padding: 16
                    text: qsTr("暂无创作任务。选择操作、目标和服务后，先预览要发送的内容。")
                    color: Theme.secondary
                    wrapMode: Text.Wrap
                    background: Rectangle { radius: 6; color: Theme.field }
                }
                objectName: "aiGenerationTaskList"
                Layout.fillWidth: true
                Layout.preferredHeight: 135
                clip: true
                spacing: 4
                model: projectController.aiGenerationTasks.filter(function(task) {
                    return task.operation !== "image_generate"
                })
                delegate: ItemDelegate {
                    required property var modelData
                    width: ListView.view.width
                    highlighted: modelData.id === dialog.selectedTaskId
                    text: dialog.operationLabel(modelData.operation) + " · "
                          + modelData.targetTitle + " · "
                          + dialog.statusLabel(modelData.status)
                    onClicked: dialog.showTask(modelData.id)
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: dialog.borderColor }

            Flickable {
                id: requestPane
                visible: selectedTask.status === "awaiting_confirmation"
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: requestContent.implicitHeight
                clip: true
                ScrollBar.vertical: ScrollBar {}

                ColumnLayout {
                    id: requestContent
                    width: requestPane.width - 16
                    spacing: 9

                    property var selectedTask: dialog.taskById(dialog.selectedTaskId)
                    Text {
                        Layout.fillWidth: true
                        text: requestContent.selectedTask.id
                              ? qsTr("发送到：%1 · 模型：%2\n服务地址：%3")
                                    .arg(requestContent.selectedTask.serviceName)
                                    .arg(requestContent.selectedTask.model)
                                    .arg(requestContent.selectedTask.endpoint)
                              : qsTr("先选择创作操作、目标和服务，再生成发送预览。")
                        color: dialog.secondaryText
                        font.pixelSize: 12
                        wrapMode: Text.WrapAnywhere
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: requestContent.selectedTask.id.length > 0
                        text: requestContent.selectedTask.networkScope === "external"
                              ? qsTr("外部服务：以下请求内容将发送至该服务。%1")
                                    .arg(requestContent.selectedTask.dataHandlingNote || qsTr("数据处理方式未知。"))
                              : qsTr("本机服务：请求将发送至已配置的本机地址。")
                        color: requestContent.selectedTask.networkScope === "external"
                               ? "#E5C895" : dialog.secondaryText
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: dialog.supportsMultipleCandidates(
                                     requestContent.selectedTask.operation)
                        text: qsTr("本次请求生成 %1 个候选方案；服务可能返回少于请求数量的候选。")
                              .arg(dialog.requestedCandidateCount(requestContent.selectedTask))
                        color: dialog.secondaryText
                        wrapMode: Text.WordWrap
                    }

                    Label { text: qsTr("系统指令（实际发送）"); color: dialog.secondaryText }
                    TextArea {
                        Accessible.name: qsTr("实际发送的系统指令，只读")
                        Keys.priority: Keys.BeforeItem
                        Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                        Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                        id: systemPreview
                        objectName: "aiSystemInstructionPreview"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 90
                        readOnly: true
                        text: requestContent.selectedTask.systemInstruction || ""
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                    }

                    Label { text: qsTr("用户消息（可在发送前删减或修改）"); color: dialog.secondaryText }
                    TextArea {
                        Accessible.name: qsTr("实际发送的用户消息，可编辑")
                        Keys.priority: Keys.BeforeItem
                        Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                        Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                        id: requestPreview
                        objectName: "aiRequestPreview"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 180
                        text: requestContent.selectedTask.requestText || ""
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Button {
                            objectName: "confirmAiSendButton"
                            text: qsTr("确认并发送")
                            primaryAction: true
                            enabled: requestContent.selectedTask.id.length > 0
                            onClicked: {
                                if (generationController.updatePreparedRequest(
                                            requestContent.selectedTask.id,
                                            systemPreview.text,
                                            requestPreview.text))
                                    generationController.submitPreparedTask(
                                                requestContent.selectedTask.id)
                            }
                        }
                        Button {
                            text: qsTr("取消发送")
                            onClicked: generationController.cancelTask(
                                           requestContent.selectedTask.id)
                        }
                    }
                }
            }

            ColumnLayout {
                id: candidatePane
                visible: selectedTask.status === "succeeded"
                         || selectedTask.status === "failed"
                         || selectedTask.status === "cancelled"
                         || selectedTask.status === "interrupted"
                         || selectedTask.status === "accepted"
                         || selectedTask.status === "rejected"
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8

                property var selectedTask: dialog.taskById(dialog.selectedTaskId)

                Text {
                    Layout.fillWidth: true
                    text: candidatePane.selectedTask.errorMessage || qsTr("候选内容")
                    color: candidatePane.selectedTask.errorMessage ? Theme.error : dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                TextArea {
                    Accessible.name: qsTr("当前候选正文，确认采用前不改正式剧本")
                    Keys.priority: Keys.BeforeItem
                    Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                    Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                    id: candidateEditor
                    objectName: "aiCandidateEditor"
                    Layout.fillWidth: true
                    Layout.preferredHeight: dialog.sceneGenerationChecklistRequired(
                                                candidatePane.selectedTask) ? 240 : -1
                    Layout.fillHeight: !dialog.sceneGenerationChecklistRequired(
                                           candidatePane.selectedTask)
                    text: candidatePane.selectedTask.candidateText || ""
                    readOnly: candidatePane.selectedTask.status !== "succeeded"
                              || candidatePane.selectedTask.operation === "script_analysis"
                    visible: candidatePane.selectedTask.operation !== "bible_suggest"
                             && !dialog.isProjectScriptTask(candidatePane.selectedTask)
                             && !dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                             && candidatePane.selectedTask.operation !== "bible_update_suggest"
                             && candidatePane.selectedTask.operation !== "story_development"
                             && !dialog.isStoryboardTask(candidatePane.selectedTask)
                             && (candidatePane.selectedTask.operation !== "script_analysis"
                                 || !dialog.scriptAnalysisReviewValid)
                             && (!dialog.scriptCandidateSetActive
                                 || !dialog.scriptPartialSelectionActive)
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    onTextEdited: {
                        if (dialog.scriptCandidateSetActive) {
                            dialog.updateScriptCandidateText(
                                        dialog.selectedScriptCandidateIndex, text)
                            dialog.resetScriptSceneRequirementStatuses()
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: dialog.isStoryboardTask(candidatePane.selectedTask)
                    text: qsTr("候选按镜头分别审核。选择要采纳的镜头后，系统将追加为待审核设计；目标镜头重写会保留旧设计候选并加入新方案。生成结果不会自动写入分镜。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                ListView {
                    id: storyboardCandidateList
                    objectName: "aiStoryboardCandidateList"
                    visible: dialog.isStoryboardTask(candidatePane.selectedTask)
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: dialog.storyboardCandidateItems
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        id: storyboardCandidateCard
                        required property int index
                        required property var modelData
                        property alias selectionCheckBox: storyboardCandidateSelection
                        width: ListView.view.width
                        height: storyboardCardContent.implicitHeight + 20
                        color: dialog.raisedColor
                        border.color: dialog.borderColor
                        radius: 5

                        ColumnLayout {
                            id: storyboardCardContent
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 6

                            CheckBox {
                                id: storyboardCandidateSelection
                                objectName: "aiStoryboardCandidateSelected_" + storyboardCandidateCard.index
                                text: qsTr("审核并采纳此镜头")
                                checked: storyboardCandidateCard.modelData.selected
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                onToggled: dialog.updateStoryboardCandidate(
                                               storyboardCandidateCard.index, "selected", checked)
                            }
                            ComboBox {
                                Accessible.name: qsTr("第%1个镜头所属场次").arg(storyboardCandidateCard.index + 1)
                                objectName: "aiStoryboardCandidateScene_" + storyboardCandidateCard.index
                                Layout.fillWidth: true
                                textRole: "label"
                                model: dialog.storyboardSceneOptions(candidatePane.selectedTask)
                                currentIndex: dialog.storyboardSceneIndex(
                                                  candidatePane.selectedTask,
                                                  storyboardCandidateCard.modelData.sceneId)
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                         && candidatePane.selectedTask.targetType !== "scene"
                                onActivated: dialog.updateStoryboardCandidate(
                                                 storyboardCandidateCard.index,
                                                 "sceneId", currentValue)
                            }
                            TextField {
                                Accessible.name: qsTr("第%1个镜头标题").arg(storyboardCandidateCard.index + 1)
                                objectName: "aiStoryboardCandidateTitle_" + storyboardCandidateCard.index
                                Layout.fillWidth: true
                                placeholderText: qsTr("镜头标题")
                                text: storyboardCandidateCard.modelData.title
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                onTextEdited: dialog.updateStoryboardCandidate(
                                                  storyboardCandidateCard.index, "title", text)
                            }
                            TextArea {
                                Accessible.name: qsTr("第%1个镜头画面描述").arg(storyboardCandidateCard.index + 1)
                                objectName: "aiStoryboardCandidateDescription_" + storyboardCandidateCard.index
                                Layout.fillWidth: true
                                Layout.preferredHeight: 72
                                placeholderText: qsTr("画面描述")
                                text: storyboardCandidateCard.modelData.description
                                wrapMode: TextEdit.Wrap
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                onTextEdited: dialog.updateStoryboardCandidate(
                                                  storyboardCandidateCard.index,
                                                  "description", text)
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 2
                                Repeater {
                                    model: [
                                        {key: "shotSize", label: qsTr("景别")},
                                        {key: "composition", label: qsTr("构图")},
                                        {key: "cameraAngle", label: qsTr("机位")},
                                        {key: "cameraMovement", label: qsTr("镜头运动")},
                                        {key: "subject", label: qsTr("主体")},
                                        {key: "action", label: qsTr("动作")},
                                        {key: "emotion", label: qsTr("情绪")},
                                        {key: "soundNotes", label: qsTr("声音提示")},
                                        {key: "durationSeconds", label: qsTr("预计秒数")}
                                    ]
                                    delegate: TextField {
                                        required property var modelData
                                        Accessible.name: modelData.label
                                        Layout.fillWidth: true
                                        placeholderText: modelData.label
                                        text: String(storyboardCandidateCard.modelData.design[
                                                          modelData.key] || "")
                                        enabled: candidatePane.selectedTask.status === "succeeded"
                                        onTextEdited: dialog.updateStoryboardCandidate(
                                                          storyboardCandidateCard.index,
                                                          "design." + modelData.key,
                                                          modelData.key === "durationSeconds"
                                                              ? (Number(text) || 0) : text)
                                    }
                                }
                            }
                            TextField {
                                Accessible.name: qsTr("来源剧本段落 ID，逗号分隔")
                                Layout.fillWidth: true
                                placeholderText: qsTr("来源段落 ID（逗号分隔）")
                                text: (storyboardCandidateCard.modelData.sourceBlockIds || []).join(", ")
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                onTextEdited: dialog.updateStoryboardCandidate(
                                                  storyboardCandidateCard.index,
                                                  "sourceBlockIds",
                                                  text.split(",").map(function(id) {
                                                      return id.trim()
                                                  }).filter(function(id) { return id.length > 0 }))
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: dialog.isStoryboardTask(candidatePane.selectedTask)
                             && !dialog.storyboardCandidateValid(candidatePane.selectedTask)
                    text: qsTr("候选结构或目标来源无效。请检查场次、来源和镜头字段，并至少勾选一个要采纳的镜头。")
                    color: Theme.error
                    wrapMode: Text.WordWrap
                }

                ComboBox {
                    Accessible.name: qsTr("当前剧本候选方案")
                    id: scriptCandidateSelector
                    objectName: "aiScriptCandidateSelector"
                    visible: dialog.supportsScriptCandidates(
                                 candidatePane.selectedTask.operation)
                             && dialog.scriptCandidateSetActive
                    enabled: !dialog.scriptPartialSelectionActive
                    Layout.fillWidth: true
                    textRole: "label"
                    model: dialog.scriptCandidateItems.map(function(item, index) {
                        return ({label: qsTr("候选 %1").arg(index + 1)})
                    })
                    currentIndex: dialog.selectedScriptCandidateIndex
                    onActivated: {
                        dialog.selectedScriptCandidateIndex = currentIndex
                        candidateEditor.text = dialog.scriptCandidateItems[currentIndex].text
                        if (dialog.isProjectScriptTask(candidatePane.selectedTask))
                            dialog.loadProjectScriptCandidate(candidateEditor.text)
                        else if (dialog.isBatchScriptRewriteTask(candidatePane.selectedTask))
                            dialog.loadBatchRewriteCandidate(candidateEditor.text)
                        dialog.resetScriptSceneRequirementStatuses()
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: scriptCandidateSelector.visible
                    text: dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                          ? qsTr("按稳定段落身份逐段预览和编辑。采纳前会重新核对目标范围、顺序和原文；任何目标变化都会使整批候选失效。")
                          : dialog.isProjectScriptTask(candidatePane.selectedTask)
                          ? qsTr("可切换方案并逐集编辑；采纳后为各集新增候选版本，正式剧本保持不变。可在版本管理中比较并恢复。")
                          : qsTr("可切换并编辑候选版本；采纳时只写入当前选中的版本。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    visible: dialog.isProjectScriptTask(candidatePane.selectedTask)
                             && !dialog.projectScriptCandidateValid(candidatePane.selectedTask)
                    text: qsTr("全剧候选格式无效、存在空正文，或剧集列表已变化。请核对候选或重新生成；当前结果不能采纳。")
                    color: Theme.error
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    visible: dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                             && !dialog.batchRewriteCandidateValid(candidatePane.selectedTask)
                    text: qsTr("批量候选结构无效，或生成后目标剧本已变化。请重新生成；整批结果不能采纳。")
                    color: Theme.error
                    wrapMode: Text.WordWrap
                }

                ListView {
                    id: batchRewriteBlockList
                    objectName: "aiBatchRewriteBlockList"
                    visible: dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: dialog.batchRewriteRows
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ColumnLayout {
                        id: batchRewriteBlockCard
                        required property int index
                        required property var modelData
                        property alias sourceSelector: batchRewriteSource
                        property alias textEditor: rewriteEditor
                        width: ListView.view.width
                        spacing: 5

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("%1 · 段落 %2")
                                  .arg(modelData.title).arg(index + 1)
                            color: dialog.primaryText
                            wrapMode: Text.WordWrap
                        }
                        ComboBox {
                            Accessible.name: qsTr("第%1段采用的候选来源").arg(index + 1)
                            id: batchRewriteSource
                            objectName: "aiBatchRewriteSource_" + index
                            Layout.fillWidth: true
                            visible: dialog.scriptCandidateItems.length > 1
                            textRole: "label"
                            model: modelData.choices
                            currentIndex: modelData.choices.findIndex(function(choice) {
                                return choice.candidateIndex === modelData.sourceIndex
                            })
                            onActivated: dialog.updateBatchRewriteSource(
                                             batchRewriteBlockCard.modelData.blockId,
                                             modelData.choices[currentIndex].candidateIndex)
                        }
                        TextArea {
                            Accessible.name: qsTr("第%1段改写候选正文").arg(index + 1)
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            id: rewriteEditor
                            objectName: "aiBatchRewriteBlockEditor_" + index
                            Layout.fillWidth: true
                            Layout.preferredHeight: 132
                            text: modelData.text
                            readOnly: candidatePane.selectedTask.status !== "succeeded"
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            onTextEdited: dialog.updateBatchRewriteBlock(index, text)
                        }
                    }
                }

                ListView {
                    id: projectScriptEpisodeList
                    objectName: "aiProjectScriptEpisodeList"
                    visible: dialog.isProjectScriptTask(candidatePane.selectedTask)
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: dialog.projectScriptEpisodeRows
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ColumnLayout {
                        required property int index
                        required property var modelData
                        property alias textEditor: episodeEditor
                        width: ListView.view.width
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("第 %1 集 · %2").arg(index + 1).arg(modelData.title)
                            color: dialog.primaryText
                        }
                        TextArea {
                            Accessible.name: qsTr("%1的剧本候选正文").arg(modelData.title)
                            Keys.priority: Keys.BeforeItem
                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                            id: episodeEditor
                            objectName: "aiProjectScriptEpisodeEditor_" + index
                            Layout.fillWidth: true
                            Layout.preferredHeight: 160
                            text: modelData.text
                            readOnly: candidatePane.selectedTask.status !== "succeeded"
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            onTextEdited: dialog.updateProjectScriptEpisode(index, text)
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: dialog.sceneGenerationChecklistRequired(
                                 candidatePane.selectedTask)
                    text: qsTr("逐项核对本场景的角色目标、冲突、说话方式和地点规则。若上下文未提供相关设定，可标记为“不适用”；如需修改，请先编辑剧本候选，再重新核对。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                ListView {
                    id: scriptSceneRequirementList
                    objectName: "aiScriptSceneRequirementList"
                    visible: dialog.sceneGenerationChecklistRequired(
                                 candidatePane.selectedTask)
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 6
                    model: dialog.scriptSceneRequirementItems
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        required property int index
                        required property var modelData
                        width: ListView.view.width
                        height: sceneRequirementCardContent.implicitHeight + 16
                        color: dialog.raisedColor
                        border.color: dialog.borderColor
                        radius: 5

                        ColumnLayout {
                            id: sceneRequirementCardContent
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 4

                            Label {
                                Layout.fillWidth: true
                                text: modelData.label
                                color: dialog.primaryText
                                font.weight: Font.DemiBold
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.details
                                color: dialog.secondaryText
                                wrapMode: Text.WordWrap
                            }
                            ComboBox {
                                Accessible.name: modelData.label + qsTr("的核对结果")
                                objectName: "aiScriptSceneRequirementStatus_"
                                             + modelData.key
                                Layout.fillWidth: true
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                model: [qsTr("待核对"), qsTr("符合"),
                                        qsTr("需调整"), qsTr("不适用")]
                                currentIndex: modelData.status === "satisfied" ? 1
                                              : modelData.status === "needs_revision" ? 2
                                              : modelData.status === "not_applicable" ? 3 : 0
                                onActivated: {
                                    var statuses = ["pending", "satisfied",
                                                    "needs_revision", "not_applicable"]
                                    dialog.updateScriptSceneRequirement(index,
                                                                        statuses[currentIndex])
                                }
                            }
                        }
                    }
                }

                CheckBox {
                    id: scriptPartialSelectionToggle
                    objectName: "aiScriptPartialSelectionToggle"
                    visible: scriptCandidateSelector.visible
                             && !dialog.isProjectScriptTask(candidatePane.selectedTask)
                             && !dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                    enabled: dialog.scriptComparisonAvailable
                    checked: dialog.scriptPartialSelectionActive
                    text: qsTr("按段落组合候选")
                    onToggled: dialog.setScriptPartialSelection(checked)
                }

                Text {
                    Layout.fillWidth: true
                    visible: scriptCandidateSelector.visible
                             && !dialog.isProjectScriptTask(candidatePane.selectedTask)
                             && !dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                             && !dialog.scriptComparisonAvailable
                    text: qsTr("候选内容无法拆分为可比较段落；可切换候选并整体采纳。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    visible: scriptPartialSelectionToggle.checked
                             && dialog.scriptComparisonAvailable
                             && !dialog.scriptCandidatesAligned
                    text: qsTr("各候选段落边界不同。你可以从任一候选添加段落，逐条编辑、调整顺序、拆分或合并，再确认组合稿。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                ListView {
                    id: scriptComparisonList
                    objectName: "aiScriptComparisonList"
                    visible: scriptPartialSelectionToggle.checked
                             && dialog.scriptComparisonAvailable
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: dialog.scriptComparisonParagraphs
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        id: paragraphComparisonCard
                        objectName: "aiScriptComparisonParagraph_" + index
                        required property int index
                        required property var modelData
                        property var paragraph: modelData
                        width: ListView.view.width
                        height: paragraphComparisonContent.implicitHeight + 20
                        color: dialog.raisedColor
                        border.color: dialog.borderColor
                        radius: 5

                        ColumnLayout {
                            id: paragraphComparisonContent
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 6

                            Text {
                                text: qsTr("段落 %1 · 选择或编辑采用内容")
                                      .arg(paragraphComparisonCard.index + 1)
                                color: dialog.primaryText
                                font.weight: Font.DemiBold
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                visible: dialog.scriptCandidatesAligned
                                Repeater {
                                    model: paragraphComparisonCard.paragraph.choices
                                    delegate: ColumnLayout {
                                        required property var modelData
                                        required property int index
                                        Layout.fillWidth: true
                                        RadioButton {
                                            objectName: "aiScriptParagraphChoice_"
                                                         + paragraphComparisonCard.index + "_" + index
                                            text: qsTr("候选 %1").arg(index + 1)
                                            checked: paragraphComparisonCard.paragraph
                                                     .selectedCandidateIndex === index
                                            onClicked: dialog.selectScriptParagraphCandidate(
                                                           paragraphComparisonCard.index, index)
                                        }
                                        TextArea {
                                            Accessible.name: qsTr("候选%1的段落原文，只读").arg(index + 1)
                                            Keys.priority: Keys.BeforeItem
                                            Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                            Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 96
                                            text: modelData.text
                                            readOnly: true
                                            wrapMode: TextEdit.Wrap
                                            selectByMouse: true
                                        }
                                    }
                                }
                            }

                            ComboBox {
                                Accessible.name: qsTr("第%1段来源方案").arg(paragraphComparisonCard.index + 1)
                                objectName: "aiScriptParagraphSource_"
                                             + paragraphComparisonCard.index
                                Layout.fillWidth: true
                                visible: !dialog.scriptCandidatesAligned
                                textRole: "label"
                                model: paragraphComparisonCard.paragraph.choices.map(
                                           function(choice) {
                                    return ({label: choice.label})
                                })
                                currentIndex: paragraphComparisonCard.paragraph
                                             .selectedCandidateIndex
                                onActivated: dialog.selectScriptParagraphCandidate(
                                                 paragraphComparisonCard.index, currentIndex)
                            }

                            Label {
                                text: qsTr("采用内容")
                                color: dialog.secondaryText
                            }
                            TextArea {
                                Accessible.name: qsTr("第%1段组合稿正文").arg(paragraphComparisonCard.index + 1)
                                Keys.priority: Keys.BeforeItem
                                Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                Layout.fillWidth: true
                                Layout.preferredHeight: 88
                                text: paragraphComparisonCard.paragraph.text
                                wrapMode: TextEdit.Wrap
                                selectByMouse: true
                                onTextEdited: dialog.updateScriptParagraphText(
                                                  paragraphComparisonCard.index, text)
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Button {
                                    objectName: "aiScriptParagraphMoveUp_"
                                                 + paragraphComparisonCard.index
                                    text: qsTr("上移")
                                    enabled: paragraphComparisonCard.index > 0
                                    onClicked: dialog.moveScriptParagraph(
                                                   paragraphComparisonCard.index, -1)
                                }
                                Button {
                                    objectName: "aiScriptParagraphMoveDown_"
                                                 + paragraphComparisonCard.index
                                    text: qsTr("下移")
                                    enabled: paragraphComparisonCard.index
                                             < dialog.scriptComparisonParagraphs.length - 1
                                    onClicked: dialog.moveScriptParagraph(
                                                   paragraphComparisonCard.index, 1)
                                }
                                Button {
                                    objectName: "aiScriptParagraphSplit_"
                                                 + paragraphComparisonCard.index
                                    text: qsTr("按空行拆分")
                                    enabled: dialog.splitScriptParagraphs(
                                                 paragraphComparisonCard.paragraph.text).length > 1
                                    onClicked: dialog.splitScriptParagraph(
                                                   paragraphComparisonCard.index)
                                }
                                Button {
                                    objectName: "aiScriptParagraphMerge_"
                                                 + paragraphComparisonCard.index
                                    text: qsTr("与上一段合并")
                                    enabled: paragraphComparisonCard.index > 0
                                    onClicked: dialog.mergeScriptParagraphWithPrevious(
                                                   paragraphComparisonCard.index)
                                }
                                Button {
                                    objectName: "aiScriptParagraphDelete_"
                                                 + paragraphComparisonCard.index
                                    text: qsTr("删除")
                                    enabled: dialog.scriptComparisonParagraphs.length > 1
                                    onClicked: dialog.removeScriptParagraph(
                                                   paragraphComparisonCard.index)
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: scriptPartialSelectionToggle.checked
                             && dialog.scriptComparisonAvailable
                    ComboBox {
                        Accessible.name: qsTr("添加段落的来源方案")
                        id: scriptSourceParagraphSelector
                        objectName: "aiScriptSourceParagraphSelector"
                        Layout.fillWidth: true
                        textRole: "label"
                        model: dialog.scriptSourceOptions().map(function(option) {
                            return ({label: option.label})
                        })
                        currentIndex: count > 0 ? 0 : -1
                    }
                    Button {
                        objectName: "addAiScriptParagraphButton"
                        text: qsTr("添加所选候选段落")
                        enabled: scriptSourceParagraphSelector.currentIndex >= 0
                        onClicked: {
                            var option = dialog.scriptSourceOptions()[
                                        scriptSourceParagraphSelector.currentIndex]
                            if (option)
                                dialog.addScriptParagraph(option.candidateIndex,
                                                          option.paragraphIndex)
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: candidatePane.selectedTask.operation === "script_analysis"
                             && dialog.scriptAnalysisReviewValid
                    text: qsTr("以下为 AI 分析建议。位置引用来自本次发送清单；请核对原文，建议不会自动修改剧本。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    visible: candidatePane.selectedTask.operation === "script_analysis"
                             && !dialog.scriptAnalysisReviewValid
                             && dialog.scriptAnalysisReviewError.length > 0
                    text: dialog.scriptAnalysisReviewError
                    color: Theme.error
                    wrapMode: Text.WordWrap
                }

                ListView {
                    id: scriptAnalysisList
                    objectName: "aiScriptAnalysisList"
                    visible: candidatePane.selectedTask.operation === "script_analysis"
                             && dialog.scriptAnalysisReviewValid
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: dialog.scriptAnalysisFindings
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        required property var modelData
                        width: ListView.view.width
                        height: analysisCardContent.implicitHeight + 20
                        color: dialog.raisedColor
                        border.color: dialog.borderColor
                        radius: 5

                        ColumnLayout {
                            id: analysisCardContent
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: modelData.sourceTitle + " · " + modelData.sourceId
                                color: dialog.accentColor
                                wrapMode: Text.WordWrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("类型：%1 · 风险：%2")
                                      .arg(dialog.scriptAnalysisCategoryLabel(
                                               modelData.category))
                                      .arg(dialog.scriptAnalysisSeverityLabel(
                                               modelData.severity))
                                color: dialog.secondaryText
                                wrapMode: Text.WordWrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("引用：%1").arg(modelData.quote)
                                color: dialog.secondaryText
                                wrapMode: Text.WordWrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("发现：%1").arg(modelData.observation)
                                color: dialog.primaryText
                                wrapMode: Text.WordWrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("原因：%1").arg(modelData.reason)
                                color: dialog.secondaryText
                                wrapMode: Text.WordWrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("建议：%1").arg(modelData.suggestion)
                                color: dialog.primaryText
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: candidatePane.selectedTask.operation === "script_analysis"
                             && dialog.scriptAnalysisReviewValid
                             && dialog.scriptAnalysisFindings.length === 0
                    text: qsTr("没有返回可定位的分析发现。")
                    color: dialog.secondaryText
                }

                Text {
                    Layout.fillWidth: true
                    visible: scriptCandidateSelector.visible
                    text: qsTr("服务返回 %1 个版本；本次请求数量为 %2。")
                          .arg(dialog.scriptCandidateItems.length)
                          .arg(dialog.requestedCandidateCount(candidatePane.selectedTask))
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    visible: candidatePane.selectedTask.operation === "story_development"
                    text: qsTr("逐项查看、修改或取消选择故事字段；只会采纳勾选的字段。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                ListView {
                    id: storyCandidateList
                    objectName: "aiStoryCandidateList"
                    visible: candidatePane.selectedTask.operation === "story_development"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: dialog.storyCandidateFields
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        required property int index
                        required property var modelData
                        width: ListView.view.width
                        height: storyCandidateContent.implicitHeight + 16
                        color: dialog.raisedColor
                        border.color: dialog.borderColor
                        radius: 5

                        ColumnLayout {
                            id: storyCandidateContent
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 6
                            CheckBox {
                                objectName: "aiStoryCandidateSelection"
                                text: modelData.label
                                checked: modelData.selected
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                onToggled: dialog.updateStoryCandidate(index, "selected", checked)
                            }
                            TextArea {
                                Accessible.name: qsTr("故事建议：") + modelData.label
                                Keys.priority: Keys.BeforeItem
                                Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                Layout.fillWidth: true
                                Layout.preferredHeight: 88
                                text: modelData.value
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                wrapMode: TextEdit.Wrap
                                selectByMouse: true
                                onTextEdited: dialog.updateStoryCandidate(index, "value", text)
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: candidatePane.selectedTask.operation === "bible_suggest"
                    text: qsTr("逐项检查、编辑或取消选择候选。新设定将以“暂定”或“待决定”保存，不会自动确认为事实。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    visible: candidatePane.selectedTask.operation === "bible_update_suggest"
                    text: qsTr("只勾选并编辑要改动的字段。确认后保留条目身份、设定类型、状态和来源；未确认时正式设定不变。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }

                ListView {
                    id: bibleUpdateCandidateList
                    objectName: "aiBibleUpdateCandidateList"
                    visible: candidatePane.selectedTask.operation === "bible_update_suggest"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: dialog.bibleUpdateCandidateItems
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        id: bibleUpdateCandidateCard
                        required property int index
                        required property var modelData
                        property var candidate: modelData
                        width: ListView.view.width
                        height: bibleUpdateCandidateContent.implicitHeight + 20
                        color: dialog.raisedColor
                        border.color: dialog.borderColor
                        radius: 5

                        ColumnLayout {
                            id: bibleUpdateCandidateContent
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8

                            Label {
                                Layout.fillWidth: true
                                visible: dialog.bibleUpdateAlternativesActive
                                text: qsTr("修改方案 %1").arg(bibleUpdateCandidateCard.candidate.candidateIndex + 1)
                                color: dialog.primaryText
                                font.weight: Font.DemiBold
                            }

                            CheckBox {
                                objectName: "aiBibleUpdateCandidateSelection"
                                text: dialog.bibleUpdateAlternativesActive
                                      ? qsTr("选择此方案") : qsTr("采纳这组修改建议")
                                checked: bibleUpdateCandidateCard.candidate.selected
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                         && bibleUpdateCandidateCard.candidate.valid
                                onToggled: dialog.updateBibleUpdateCandidate(
                                               bibleUpdateCandidateCard.index, "selected", checked)
                            }

                            TextArea {
                                Accessible.name: qsTr("设定修改候选原文，只读")
                                Keys.priority: Keys.BeforeItem
                                Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                Layout.fillWidth: true
                                Layout.preferredHeight: 100
                                visible: !bibleUpdateCandidateCard.candidate.valid
                                text: bibleUpdateCandidateCard.candidate.rawText
                                readOnly: true
                                wrapMode: TextEdit.Wrap
                            }

                            Repeater {
                                model: bibleUpdateCandidateCard.candidate.fields
                                delegate: ColumnLayout {
                                    required property int index
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 3

                                    CheckBox {
                                        objectName: "aiBibleUpdateFieldSelection_"
                                                     + bibleUpdateCandidateCard.index + "_"
                                                     + index
                                        text: modelData.label
                                        checked: modelData.selected
                                        enabled: candidatePane.selectedTask.status === "succeeded"
                                        onToggled: dialog.updateBibleUpdateField(
                                                       bibleUpdateCandidateCard.index,
                                                       index, "selected", checked)
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: qsTr("当前：%1").arg(modelData.original || qsTr("（空）"))
                                        color: dialog.secondaryText
                                        wrapMode: Text.WordWrap
                                    }
                                    TextField {
                                        Accessible.name: qsTr("设定建议值：") + modelData.label
                                        Layout.fillWidth: true
                                        visible: modelData.key !== "description"
                                        placeholderText: qsTr("建议值")
                                        text: modelData.value
                                        enabled: candidatePane.selectedTask.status === "succeeded"
                                        onTextEdited: dialog.updateBibleUpdateField(
                                                          bibleUpdateCandidateCard.index,
                                                          index, "value", text)
                                    }
                                    TextArea {
                                        Accessible.name: qsTr("设定建议值：") + modelData.label
                                        Keys.priority: Keys.BeforeItem
                                        Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                        Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                        Layout.fillWidth: true
                                        visible: modelData.key === "description"
                                        Layout.preferredHeight: 72
                                        placeholderText: qsTr("建议值")
                                        text: modelData.value
                                        enabled: candidatePane.selectedTask.status === "succeeded"
                                        wrapMode: TextEdit.Wrap
                                        onTextEdited: dialog.updateBibleUpdateField(
                                                          bibleUpdateCandidateCard.index,
                                                          index, "value", text)
                                    }
                                }
                            }
                        }
                    }
                }

                ListView {
                    id: bibleCandidateList
                    objectName: "aiBibleCandidateList"
                    visible: candidatePane.selectedTask.operation === "bible_suggest"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    model: dialog.bibleCandidateItems
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        id: bibleCandidateCard
                        required property int index
                        required property var modelData
                        width: ListView.view.width
                        height: bibleCandidateContent.implicitHeight + 20
                        color: dialog.raisedColor
                        border.color: dialog.borderColor
                        radius: 5

                        property var candidate: modelData

                        ColumnLayout {
                            id: bibleCandidateContent
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 6

                            CheckBox {
                                objectName: "aiBibleCandidateSelection"
                                text: qsTr("采纳此候选")
                                checked: bibleCandidateCard.candidate.selected
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                onToggled: dialog.updateBibleCandidate(
                                               bibleCandidateCard.index, "selected", checked)
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: qsTr("类型"); color: dialog.secondaryText }
                                ComboBox {
                                    Accessible.name: qsTr("第%1项设定候选类型").arg(bibleCandidateCard.index + 1)
                                    id: bibleCandidateType
                                    Layout.fillWidth: true
                                    textRole: "label"
                                    valueRole: "key"
                                    model: dialog.bibleTypeOptions()
                                    currentIndex: Math.max(0, indexOfValue(bibleCandidateCard.candidate.type))
                                    enabled: candidatePane.selectedTask.status === "succeeded"
                                    onActivated: dialog.updateBibleCandidate(
                                                     bibleCandidateCard.index, "type", currentValue)
                                }
                                Label { text: qsTr("状态"); color: dialog.secondaryText }
                                ComboBox {
                                    Accessible.name: qsTr("第%1项设定候选确定性状态").arg(bibleCandidateCard.index + 1)
                                    Layout.fillWidth: true
                                    textRole: "label"
                                    valueRole: "key"
                                    model: [
                                        {key: "provisional", label: qsTr("暂定")},
                                        {key: "undecided", label: qsTr("待决定")}
                                    ]
                                    currentIndex: Math.max(0, indexOfValue(
                                                              bibleCandidateCard.candidate.certaintyStatus))
                                    enabled: candidatePane.selectedTask.status === "succeeded"
                                    onActivated: dialog.updateBibleCandidate(
                                                     bibleCandidateCard.index, "certaintyStatus", currentValue)
                                }
                            }
                            TextField {
                                Accessible.name: qsTr("第%1项设定候选名称").arg(bibleCandidateCard.index + 1)
                                Layout.fillWidth: true
                                placeholderText: qsTr("设定名称")
                                text: bibleCandidateCard.candidate.name
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                onTextEdited: dialog.updateBibleCandidate(
                                                  bibleCandidateCard.index, "name", text)
                            }
                            TextArea {
                                Accessible.name: qsTr("第%1项设定候选简介").arg(bibleCandidateCard.index + 1)
                                Keys.priority: Keys.BeforeItem
                                Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                                Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                                Layout.fillWidth: true
                                Layout.preferredHeight: 66
                                placeholderText: qsTr("简要说明")
                                text: bibleCandidateCard.candidate.description
                                enabled: candidatePane.selectedTask.status === "succeeded"
                                wrapMode: TextEdit.Wrap
                                onTextEdited: dialog.updateBibleCandidate(
                                                  bibleCandidateCard.index, "description", text)
                            }
                            Repeater {
                                model: dialog.bibleDetailFields(bibleCandidateCard.candidate.type)
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.preferredWidth: 95
                                        text: modelData.label
                                        color: dialog.secondaryText
                                        wrapMode: Text.WordWrap
                                    }
                                    TextField {
                                        Accessible.name: qsTr("第%1项设定候选：%2").arg(bibleCandidateCard.index + 1).arg(modelData.label)
                                        Layout.fillWidth: true
                                        placeholderText: modelData.label
                                        text: bibleCandidateCard.candidate.details[modelData.key] || ""
                                        enabled: candidatePane.selectedTask.status === "succeeded"
                                        onTextEdited: dialog.updateBibleCandidateDetail(
                                                          bibleCandidateCard.index,
                                                          modelData.key, text)
                                    }
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    visible: candidatePane.selectedTask.status === "succeeded"
                    Button {
                        objectName: "saveAiCandidateAsVersionButton"
                        text: qsTr("另存为独立剧本版本")
                        visible: dialog.supportsIndependentScriptVersion(
                                     candidatePane.selectedTask.operation)
                                 && !dialog.isProjectScriptTask(candidatePane.selectedTask)
                                 && !dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                        onClicked: {
                            var candidateText = dialog.candidateTextToSave(
                                        candidatePane.selectedTask)
                            if (projectController.updateAiTaskCandidate(
                                        candidatePane.selectedTask.id, candidateText))
                                projectController.saveAiTaskCandidateAsScriptVersion(
                                            candidatePane.selectedTask.id)
                        }
                    }
                    Button {
                        objectName: "saveAllAiCandidatesAsVersionsButton"
                        text: qsTr("全部候选另存为版本")
                        visible: dialog.supportsScriptCandidates(
                                     candidatePane.selectedTask.operation)
                                 && dialog.scriptCandidateSetActive
                                 && !dialog.isProjectScriptTask(candidatePane.selectedTask)
                                 && !dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                        onClicked: {
                            var candidateText = dialog.candidateTextToSave(
                                        candidatePane.selectedTask)
                            if (projectController.updateAiTaskCandidate(
                                        candidatePane.selectedTask.id, candidateText))
                                projectController.saveAiTaskCandidatesAsScriptVersions(
                                            candidatePane.selectedTask.id)
                        }
                    }
                    Button {
                        objectName: "saveAiCandidateChangesButton"
                        text: qsTr("保存候选修改")
                        visible: candidatePane.selectedTask.operation !== "script_analysis"
                                 && !dialog.isStoryboardTask(candidatePane.selectedTask)
                        onClicked: projectController.updateAiTaskCandidate(
                                       candidatePane.selectedTask.id,
                                       dialog.candidateTextToSave(candidatePane.selectedTask))
                    }
                    Button {
                        objectName: "acceptAiBibleCandidatesButton"
                        text: qsTr("采纳候选")
                        primaryAction: true
                        visible: candidatePane.selectedTask.operation !== "script_analysis"
                                 && !dialog.isStoryboardTask(candidatePane.selectedTask)
                        enabled: (!dialog.scriptPartialSelectionActive
                                  || dialog.scriptCompositionValid())
                                 && (!dialog.isBatchScriptRewriteTask(candidatePane.selectedTask)
                                     || dialog.batchRewriteCandidateValid(
                                         candidatePane.selectedTask))
                                 && (!dialog.isProjectScriptTask(candidatePane.selectedTask)
                                     || dialog.projectScriptCandidateValid(candidatePane.selectedTask))
                                 && (candidatePane.selectedTask.operation !== "bible_update_suggest"
                                     || dialog.bibleUpdateSelectionValid())
                                 && (!dialog.sceneGenerationChecklistRequired(
                                         candidatePane.selectedTask)
                                     || dialog.sceneGenerationChecklistComplete())
                        onClicked: {
                            var candidateJson = dialog.candidateTextForAcceptance(
                                        candidatePane.selectedTask)
                            if (projectController.updateAiTaskCandidate(
                                        candidatePane.selectedTask.id, candidateJson)) {
                                if (candidatePane.selectedTask.operation === "bible_suggest")
                                    projectController.acceptAiBibleCandidates(
                                                candidatePane.selectedTask.id, candidateJson)
                                else if (candidatePane.selectedTask.operation
                                         === "bible_update_suggest")
                                    projectController.acceptAiBibleUpdateCandidates(
                                                candidatePane.selectedTask.id, candidateJson)
                                else
                                    projectController.acceptAiTask(candidatePane.selectedTask.id)
                            }
                        }
                    }
                    Button {
                        objectName: "acceptAiStoryboardCandidatesButton"
                        text: qsTr("采纳勾选的镜头")
                        primaryAction: true
                        visible: dialog.isStoryboardTask(candidatePane.selectedTask)
                                 && candidatePane.selectedTask.status === "succeeded"
                        enabled: dialog.storyboardCandidateValid(candidatePane.selectedTask)
                        onClicked: projectController.acceptAiStoryboardCandidates(
                                       candidatePane.selectedTask.id,
                                       dialog.storyboardCandidateJson())
                    }
                    Button {
                        text: qsTr("拒绝候选")
                        onClicked: projectController.rejectAiTask(candidatePane.selectedTask.id)
                    }
                    Text {
                        visible: candidatePane.selectedTask.operation === "script_analysis"
                        text: qsTr("分析结果只作为建议展示，不会自动改写剧本。")
                        color: dialog.secondaryText
                        wrapMode: Text.WordWrap
                    }
                }

                Button {
                    visible: candidatePane.selectedTask.status === "failed"
                             || candidatePane.selectedTask.status === "cancelled"
                             || candidatePane.selectedTask.status === "interrupted"
                    text: qsTr("复核请求后重新尝试")
                    onClicked: {
                        var retryId = generationController.prepareRetry(
                                          candidatePane.selectedTask.id)
                        if (retryId.length > 0)
                            dialog.showTask(retryId)
                    }
                }
            }

            ColumnLayout {
                visible: selectedTask.status === "running"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Text {
                    Layout.fillWidth: true
                    text: qsTr("请求已提交，等待服务返回。取消只会尽力终止本地等待；服务端是否已收到或停止处理无法确认。")
                    color: dialog.secondaryText
                    wrapMode: Text.WordWrap
                }
                Button {
                    text: qsTr("请求取消")
                    onClicked: generationController.cancelTask(selectedTask.id)
                }
            }

            Text {
                visible: selectedTask.id.length === 0
                Layout.fillWidth: true
                Layout.fillHeight: true
                text: qsTr("准备的任务、请求预览和生成候选会保存在当前作品中。候选经你确认后才会写入正式故事或剧本。")
                color: dialog.secondaryText
                wrapMode: Text.WordWrap
            }
        }
    }

    }

    readonly property var selectedTask: taskById(selectedTaskId)
    property int draftValidationRevision: 0

    Connections {
        target: projectController
        function onDraftChanged() {
            dialog.draftValidationRevision += 1
        }
        function onAiGenerationTasksChanged() {
            if (dialog.selectedTaskId.length === 0 && projectController.aiGenerationTasks.length > 0)
                dialog.selectedTaskId = projectController.aiGenerationTasks[0].id
            dialog.loadBibleCandidateReview(dialog.taskById(dialog.selectedTaskId))
            dialog.loadBibleUpdateCandidateReview(dialog.taskById(dialog.selectedTaskId))
            dialog.loadStoryCandidateReview(dialog.taskById(dialog.selectedTaskId))
            dialog.loadScriptCandidateReview(dialog.taskById(dialog.selectedTaskId))
            dialog.loadScriptAnalysisReview(dialog.taskById(dialog.selectedTaskId))
            dialog.loadStoryboardCandidateReview(dialog.taskById(dialog.selectedTaskId))
        }
    }
}
