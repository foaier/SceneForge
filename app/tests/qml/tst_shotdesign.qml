import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "ShotDesignWorkflow"
    when: windowShown
    property var appWindow: null
    property string shotId: ""
    Component {
        id: windowComponent
        ApplicationWindow {
            visible: true
            width: 900
            height: 620
            SceneForgeApp.ShotDesignDialog { projects: projectController }
        }
    }
    Component { id: mainComponent; SceneForgeApp.Main { visible: true; width: 900; height: 620 } }
    function snapshot() {
        return projectController.shots.find(function(shot) { return shot.id === shotId })
    }
    function init() {
        failOnWarning(/file:.*ShotDesignDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/shot-ui-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("手工分镜", ""))
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        shotId = projectController.shots[0].id
        appWindow = windowComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        appWindow.destroy()
        appWindow = null
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openDialog() {
        var dialog = findChild(appWindow, "shotDesignDialog")
        dialog.showShot(snapshot())
        tryCompare(dialog, "opened", true)
        tryCompare(findChild(dialog, "shotDesignDescription"), "activeFocus", true)
        return dialog
    }
    function tabTo(item) {
        for (var i = 0; i < 35 && !item.activeFocus; ++i) keyClick(Qt.Key_Tab)
        verify(item.activeFocus, "未能通过 Tab 到达 " + item.objectName)
    }
    function test_keyboardEditSwitchAndApply() {
        var dialog = openDialog()
        var description = findChild(dialog, "shotDesignDescription")
        keyClick(Qt.Key_A)
        keyClick(Qt.Key_Return)
        keyClick(Qt.Key_B)
        compare(snapshot().description, "")
        var toggle = findChild(dialog, "shotProfessionalView")
        tabTo(toggle)
        keyClick(Qt.Key_Space)
        verify(dialog.professional)
        var duration = findChild(dialog, "shotDesignDuration")
        tabTo(duration)
        keyClick(Qt.Key_3)
        keyClick(Qt.Key_Period)
        keyClick(Qt.Key_5)
        var subject = findVisual(dialog.contentItem, "shotDesign_subject")
        tabTo(subject)
        keyClick(Qt.Key_C)
        var sound = findVisual(dialog.contentItem, "shotDesign_soundNotes")
        tabTo(sound)
        keyClick(Qt.Key_D)
        var viewport = sound.mapToItem(appWindow.contentItem, 0, 0)
        verify(viewport.y >= 0 && viewport.y + sound.height < appWindow.height)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".shot-design.png")
        tabTo(toggle)
        keyClick(Qt.Key_Space)
        verify(!dialog.professional)
        compare(description.text.toLowerCase(), "a\nb")
        tabTo(toggle)
        keyClick(Qt.Key_Space)
        compare(subject.text.toLowerCase(), "c")
        compare(sound.text.toLowerCase(), "d")
        var apply = findChild(dialog, "applyShotDesign")
        tabTo(apply)
        keyClick(Qt.Key_Space)
        verify(dialog.localError === "", dialog.localError)
        tryCompare(dialog, "visible", false)
        compare(snapshot().description.toLowerCase(), "a\nb")
        compare(snapshot().design.durationSeconds, 3.5)
        compare(snapshot().design.subject.toLowerCase(), "c")
        compare(snapshot().design.soundNotes.toLowerCase(), "d")
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(snapshot().design.durationSeconds, 3.5)
        compare(snapshot().design.soundNotes.toLowerCase(), "d")
    }
    function test_cancelAndInvalidDurationPreserveShot() {
        var baseline = JSON.stringify(snapshot())
        var dialog = openDialog()
        findChild(dialog, "shotDesignDescription").text = "未采用画面"
        findChild(dialog, "shotDesignDuration").text = "-5"
        dialog.apply()
        verify(dialog.visible && dialog.localError.length > 0)
        compare(JSON.stringify(snapshot()), baseline)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(JSON.stringify(snapshot()), baseline)
    }
    function test_visualToneDeviationRequiresReasonAndPersists() {
        verify(projectController.createBibleItem(
            "visual_tone", "冷青与钨丝暖光", "室内以冷青为主，人物关键时刻使用钨丝暖光。"))
        var toneId = projectController.bibleItems.find(function(item) {
            return item.name === "冷青与钨丝暖光"
        }).id
        verify(projectController.setEpisodeBibleReference(toneId, true))
        verify(projectController.setShotBibleReference(shotId, toneId, true))
        var dialog = openDialog()
        verify(findChild(dialog, "shotVisualToneContext").text.indexOf("冷青与钨丝暖光") >= 0)
        var deviation = findChild(dialog, "shotVisualToneDeviation")
        deviation.currentIndex = 1
        var reason = findChild(dialog, "shotVisualToneDeviationReason")
        reason.text = "这是主角回忆片段，画面有意转为过曝暖色。"
        dialog.apply()
        compare(dialog.localError, "")
        compare(snapshot().design.visualToneDeviation, "intentional")
        compare(snapshot().design.visualToneDeviationReason, reason.text)
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(snapshot().design.visualToneDeviation, "intentional")
        compare(snapshot().design.visualToneDeviationReason, "这是主角回忆片段，画面有意转为过曝暖色。")

        dialog.showShot(snapshot())
        deviation = findChild(dialog, "shotVisualToneDeviation")
        compare(deviation.currentIndex, 1)
        reason = findChild(dialog, "shotVisualToneDeviationReason")
        reason.text = ""
        dialog.apply()
        verify(dialog.visible && dialog.localError.length > 0)
        compare(snapshot().design.visualToneDeviationReason, "这是主角回忆片段，画面有意转为过曝暖色。")
        dialog.close()
    }
    function test_candidateCompareRejectRestoreAdoptAndPersist() {
        var dialog = openDialog()
        var candidateName = findChild(dialog, "shotCandidateTitle")
        dialog.candidateTitle = "低机位缓推"
        findChild(dialog, "shotDesignDescription").text = "钟摆停下后，林岚抬眼看向窗外。"
        var candidateSubject = findVisual(dialog.contentItem, "shotDesign_subject")
        if (!candidateSubject) {
            findChild(dialog, "shotProfessionalView").checked = true
            dialog.professional = true
            candidateSubject = findVisual(dialog.contentItem, "shotDesign_subject")
        }
        var candidateDesign = Object.assign({}, dialog.design)
        candidateDesign.subject = "林岚与停摆的钟"
        dialog.design = candidateDesign
        var before = JSON.stringify(snapshot())
        findChild(dialog, "saveShotDesignCandidate").clicked()
        tryCompare(findChild(dialog, "shotDesignCandidates"), "count", 1)
        compare(snapshot().description, "")
        compare(snapshot().design.subject, "")
        var candidate = snapshot().designCandidates[0]
        compare(candidate.title, "低机位缓推")
        compare(candidate.status, "candidate")
        verify(candidate.id.length > 0)
        verify(JSON.stringify(snapshot()) !== before)
        var candidateRepeater = findChild(dialog, "shotDesignCandidates")
        var candidateCard = candidateRepeater.itemAt(0)
        verify(candidateCard, "候选卡片未实例化")
        var compareCandidate = findChild(candidateCard, "compareShotCandidate_" + candidate.id)
        verify(compareCandidate, "比较按钮未显示")
        compareCandidate.clicked()
        findChild(candidateCard, "rejectShotCandidate_" + candidate.id).clicked()
        tryVerify(function() { return snapshot().designCandidates[0].status === "rejected" })
        compare(snapshot().description, "")
        candidateCard = candidateRepeater.itemAt(0)
        findChild(candidateCard, "rejectShotCandidate_" + candidate.id).clicked()
        tryVerify(function() { return snapshot().designCandidates[0].status === "candidate" })
        candidateCard = candidateRepeater.itemAt(0)
        findChild(candidateCard, "adoptShotCandidate_" + candidate.id).clicked()
        tryVerify(function() { return snapshot().description === "钟摆停下后，林岚抬眼看向窗外。" })
        compare(snapshot().design.subject, "林岚与停摆的钟")
        compare(snapshot().designCandidates[0].status, "accepted")
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(snapshot().designCandidates[0].id, candidate.id)
        compare(snapshot().designCandidates[0].status, "accepted")
        compare(snapshot().description, "钟摆停下后，林岚抬眼看向窗外。")
    }
    function test_storyboardVersionPreviewAndRestore() {
        var dialog = openDialog()
        var panel = findChild(dialog, "shotboardVersionsPanel")
        verify(panel)
        panel.versionTitle = "夜景路线"
        findChild(panel, "saveStoryboardVersion").clicked()
        tryVerify(function() { return projectController.storyboardVersions.length === 1 })
        var version = projectController.storyboardVersions[0]
        verify(projectController.updateShot(shotId, "新路线镜头", "新路线画面"))
        verify(projectController.createShot(projectController.scenes[0].id))
        panel.showPreview(version.id)
        verify(panel.preview.canRestore)
        compare(panel.preview.changedCount, 1)
        compare(panel.preview.removedCount, 1)
        findChild(panel, "restoreStoryboardVersion").clicked()
        compare(projectController.shots.length, 1)
        compare(projectController.shots[0].description, "")
        compare(projectController.storyboardVersions.length, 2)
    }
    function test_staleEditCannotOverwrite() {
        var dialog = openDialog()
        findChild(dialog, "shotDesignDescription").text = "窗口内草案"
        verify(projectController.updateShot(shotId, "外部更改", "更新后的画面"))
        dialog.apply()
        verify(dialog.visible && dialog.localError.indexOf("已变化") >= 0)
        compare(snapshot().description, "更新后的画面")
        dialog.close()
        tryCompare(dialog, "visible", false)
        dialog = openDialog()
        compare(findChild(dialog, "shotDesignDescription").text, "更新后的画面")
    }
    function findVisual(item, name) {
        if (item.objectName === name) return item
        if (!item.children) return null
        for (var i = 0; i < item.children.length; ++i) {
            var found = findVisual(item.children[i], name)
            if (found) return found
        }
        return null
    }
    function test_mainEntryAndStableOrdering() {
        verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.createVisualReference(projectController.scenes[0].id))
        var reference = projectController.visualReferences[0].id
        verify(projectController.setVisualReferenceShot(reference, shotId, true))
        appWindow.destroy()
        appWindow = mainComponent.createObject(null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
        var repeater = findChild(appWindow, "shotsRepeater")
        tryCompare(repeater, "count", 2)
        var firstCard = repeater.itemAt(0)
        verify(!findVisual(firstCard, "moveShotUp_" + shotId).enabled)
        findVisual(firstCard, "editShotDesign_" + shotId).clicked()
        var dialog = findChild(appWindow, "shotDesignDialog")
        tryCompare(dialog, "opened", true)
        dialog.close()
        tryCompare(dialog, "visible", false)
        findVisual(repeater.itemAt(0), "moveShotDown_" + shotId).clicked()
        compare(projectController.shots[1].id, shotId)
        compare(projectController.visualReferences[0].shotIds[0], shotId)
        var workflow = findVisual(repeater.itemAt(1), "shotWorkflow_" + shotId)
        verify(workflow)
        compare(workflow.currentIndex, 0)
        compare(workflow.Accessible.name, "镜头 1的制作进度")
        var contentStatus = snapshot().contentStatus
        workflow.forceActiveFocus()
        keyClick(Qt.Key_Space)
        tryCompare(workflow.popup, "visible", true)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Return)
        compare(snapshot().workflowStatus, "to_generate")
        compare(snapshot().contentStatus, contentStatus)
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        var path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(snapshot().workflowStatus, "to_generate")

        verify(projectController.createScriptBlock("dialogue", projectController.scenes[0].id))
        var dialogue = projectController.scriptBlocks[projectController.scriptBlocks.length - 1]
        var longDialogue = "林岚：钟停了。" + "我走过街角时，听见修表铺里的钟一起响了。".repeat(5)
        verify(projectController.updateScriptBlock(dialogue.id, "dialogue", longDialogue))
        verify(projectController.createScriptBlock("music", projectController.scenes[0].id))
        var music = projectController.scriptBlocks[projectController.scriptBlocks.length - 1]
        verify(projectController.updateScriptBlock(music.id, "music", "远处传来低沉的钟声。"))
        verify(projectController.createBibleItem("character", "林岚", "修表匠，左手戴旧伤疤。"))
        var character = projectController.bibleItems[projectController.bibleItems.length - 1]
        repeater = findChild(appWindow, "shotsRepeater")
        var card = repeater.itemAt(1)
        var dialogueLink = null
        var musicLink = null
        var characterLink = null
        tryVerify(function() {
            dialogueLink = findVisual(card, "shotScriptBlockLink_" + shotId + "_" + dialogue.id)
            musicLink = findVisual(card, "shotScriptBlockLink_" + shotId + "_" + music.id)
            characterLink = findVisual(card, "shotBibleItemLink_" + shotId + "_" + character.id)
            return dialogueLink && musicLink && characterLink
        })
        verify(dialogueLink.text.indexOf("对白") >= 0 && dialogueLink.text.indexOf("林岚：钟停了。") >= 0)
        var associations = findVisual(card, "shotAssociationsPanel_" + shotId)
        tryVerify(function() {
            return dialogueLink.contentItem.lineCount > 1 &&
                   dialogueLink.mapToItem(associations, dialogueLink.width, 0).x <= associations.width + 1 &&
                   dialogueLink.contentItem.paintedHeight <= dialogueLink.contentItem.height + 1
        }, 5000, "长剧本摘录应在分镜卡片内完整换行")
        verify(musicLink.text.indexOf("音乐") >= 0 && musicLink.text.indexOf("远处传来低沉的钟声。") >= 0)
        verify(dialogueLink.Accessible.description.indexOf("剧本原文：" + longDialogue) >= 0)
        verify(characterLink.text.indexOf("角色 · 林岚") >= 0)
        verify(characterLink.Accessible.description.indexOf("修表匠，左手戴旧伤疤。") >= 0)
        dialogueLink.forceActiveFocus()
        keyClick(Qt.Key_Space)
        compare(snapshot().scriptBlockIds.includes(dialogue.id), true)
        tryVerify(function() {
            musicLink = findChild(findChild(appWindow, "shotsRepeater").itemAt(1),
                                  "shotScriptBlockLink_" + shotId + "_" + music.id)
            return musicLink !== null
        })
        musicLink.forceActiveFocus()
        keyClick(Qt.Key_Space)
        compare(snapshot().scriptBlockIds.includes(music.id), true)
        tryVerify(function() {
            characterLink = findChild(findChild(appWindow, "shotsRepeater").itemAt(1),
                                      "shotBibleItemLink_" + shotId + "_" + character.id)
            return characterLink !== null
        })
        characterLink.forceActiveFocus()
        keyClick(Qt.Key_Space)
        compare(snapshot().bibleItemIds.includes(character.id), true)
        tryVerify(function() {
            card = findChild(appWindow, "shotsRepeater").itemAt(1)
            return findVisual(card, "shotAssociationsDownstreamNote") !== null
        })
        var downstreamNote = findVisual(card, "shotAssociationsDownstreamNote")
        verify(downstreamNote.text.indexOf("字幕") >= 0)
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 5000)
        path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(snapshot().scriptBlockIds.includes(dialogue.id), true)
        compare(snapshot().scriptBlockIds.includes(music.id), true)
        compare(snapshot().bibleItemIds.includes(character.id), true)
    }
}
