import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as App

TestCase {
    name: "VisualAssetsWorkflow"
    when: windowShown
    property var host: null
    property string reference: ""
    Component { id: windowComponent; App.Main { visible: true; width: 900; height: 620 } }
    function init() {
        failOnWarning(/file:.*VisualAssetsDialog.qml|Unable to assign \[undefined\] to bool/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/visual-" + Date.now()))
        verify(projectController.createProject("图片测试", "") && projectController.createScene())
        verify(projectController.createVisualReference(projectController.scenes[0].id))
        reference = projectController.visualReferences[0].id
        host = windowComponent.createObject(null)
        host.requestActivate(); tryCompare(host, "active", true)
    }
    function cleanup() {
        if (host) host.destroy()
        host = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function activate(item) { verify(item); item.forceActiveFocus(); tryCompare(item, "activeFocus", true); keyClick(Qt.Key_Space) }
    function openWithImage() {
        let dialog = findChild(host, "visualAssetsDialog")
        dialog.showReference(reference); tryCompare(dialog, "opened", true)
        dialog.acceptImage(visualImageFixture)
        verify(dialog.selectedId.length > 0)
        tryCompare(findChild(dialog, "visualAssetPreview"), "status", Image.Ready, 5000)
        return dialog
    }
    function test_rightsKeyboardAndReopen() {
        let dialog = openWithImage()
        let rights = findChild(dialog, "visualAssetRights")
        rights.forceActiveFocus(); keyClick(Qt.Key_End)
        compare(rights.currentIndex, 2)
        activate(findChild(dialog, "saveVisualAsset"))
        verify(projectController.errorMessage.length > 0)
        let note = findChild(dialog, "visualAssetRightsNote")
        note.forceActiveFocus(); keyClick(Qt.Key_A)
        keyClick(Qt.Key_Return); keyClick(Qt.Key_B)
        keyClick(Qt.Key_Tab)
        tryCompare(findChild(dialog, "visualAssetStatus"), "activeFocus", true)
        keyClick(Qt.Key_Down)
        compare(findChild(dialog, "visualAssetStatus").currentIndex, 1)
        activate(findChild(dialog, "saveVisualAsset"))
        compare(projectController.errorMessage, "")
        compare(projectController.visualReferences[0].assets[0].status, "accepted")
        grabImage(host.contentItem).save(documentImportScreenshotPath + ".visual-assets.png")
        dialog.close(); tryCompare(dialog, "opened", false)
        let path = projectController.currentProjectPath
        verify(projectController.closeProject() && projectController.openProject(path))
        compare(projectController.visualReferences[0].assets[0].rightsNote.toLowerCase(), "a\nb")
    }
    function test_staleAndRemoveCancel() {
        let dialog = openWithImage()
        let id = dialog.selectedId
        verify(projectController.updateVisualImage(projectController.visualReferenceSnapshot(reference), id, {source: "来源已调整"}))
        activate(findChild(dialog, "saveVisualAsset"))
        verify(projectController.errorMessage.length > 0)
        compare(projectController.visualReferences[0].assets[0].source, "来源已调整")
        dialog.refresh()
        activate(findChild(dialog, "removeVisualAsset"))
        let confirmation = findChild(dialog, "removeVisualAssetConfirmation")
        tryCompare(confirmation, "opened", true)
        keyClick(Qt.Key_Escape); tryCompare(confirmation, "opened", false)
        compare(projectController.visualReferences[0].assets.length, 1)
        dialog.close()
    }
    function test_adoptCandidateKeepsPreviousImage() {
        let dialog = openWithImage()
        compare(projectController.visualReferences[0].assets[0].status, "candidate")
        activate(findChild(dialog, "adoptVisualAsset"))
        compare(projectController.visualReferences[0].assets[0].status, "accepted")
        dialog.close()
    }
    function test_imageGenerationDialogOpensWithoutSending() {
        let dialog = findChild(host, "visualAssetsDialog")
        const before = projectController.aiGenerationTasks.length
        dialog.showReference(reference)
        const generator = findChild(dialog, "imageGenerationDialog")
        generator.openForReference(reference)
        tryCompare(generator, "opened", true)
        compare(findChild(generator, "imageGenerationPrompt").text, "")
        verify(!findChild(generator, "previewImageGenerationRequest").enabled)
        compare(projectController.aiGenerationTasks.length, before)
        generator.close()
        dialog.close()
    }
    function test_imageGenerationControlsExposeDistinctAccessibleNames() {
        verify(projectController.createShot(projectController.scenes[0].id))
        const shotId = projectController.shots[0].id
        verify(projectController.setVisualReferenceShot(reference, shotId, true))
        verify(projectController.createBibleItem("character", "参考角色", "仅用于辅助技术名称检查。"))
        const bibleItem = projectController.bibleItems[projectController.bibleItems.length - 1]
        verify(projectController.setVisualReferenceBibleItem(reference, bibleItem.id, true))

        const assets = openWithImage()
        const imageId = assets.selectedId
        const generator = findChild(assets, "imageGenerationDialog")
        generator.openForReference(reference)
        tryCompare(generator, "opened", true)

        const namedControls = [
            ["imageGenerationService", "图片生成服务"],
            ["imageGenerationPrompt", "图片生成要求"],
            ["includeReferenceDescription", "发送视觉参考说明与用途"],
            ["includeRelatedScene", "发送关联场次信息"],
            ["includeRelatedShots", "发送关联镜头设计"],
            ["includeRelatedScript", "发送关联镜头或场次的剧本段落"],
            ["includeRelatedBible", "发送关联创作设定"],
            ["imageGenerationSize", "图片画幅"],
            ["imageGenerationCandidateCount", "候选图片数量"]
        ]
        for (const [objectName, expectedName] of namedControls) {
            const control = findChild(generator, objectName)
            verify(control, objectName)
            const accessible = accessibilityTestProbe.accessibleState(control)
            compare(accessible.name, expectedName, objectName)
            verify(accessible.focusable, objectName + " must be keyboard accessible")
        }
        const inputAssets = findChild(generator, "imageGenerationReferenceAssets")
        verify(inputAssets)
        compare(inputAssets.count, 1)
        const imageInput = inputAssets.itemAt(0)
        const imageInputAccessible = accessibilityTestProbe.accessibleState(imageInput)
        compare(imageInput.objectName, "imageGenerationReferenceAsset_" + imageId)
        compare(imageInputAccessible.name, "选作图像参考：visual-fixture.png（候选）")
        verify(imageInputAccessible.focusable)
        compare(projectController.aiGenerationTasks.length, 0)
        generator.close()
        assets.close()
    }
    function test_imageInputForcesSingleCandidateAndReleasesSelector() {
        verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.setVisualReferenceShot(
            reference, projectController.shots[0].id, true))
        const assets = openWithImage()
        const generator = findChild(assets, "imageGenerationDialog")
        generator.openForReference(reference)
        tryCompare(generator, "opened", true)

        const inputs = findChild(generator, "imageGenerationReferenceAssets")
        verify(inputs)
        compare(inputs.count, 1)
        const imageInput = inputs.itemAt(0)
        const candidateCount = findChild(generator, "imageGenerationCandidateCount")
        verify(imageInput && candidateCount)
        compare(generator.requestedCandidateCount, 2)
        verify(candidateCount.enabled)

        imageInput.forceActiveFocus(Qt.TabFocusReason)
        tryCompare(imageInput, "activeFocus", true)
        keyClick(Qt.Key_Space)
        compare(imageInput.checked, true)
        compare(generator.selectedAssetIds.length, 1)
        compare(generator.requestedCandidateCount, 1)
        compare(candidateCount.currentIndex, 0)
        tryVerify(function() { return !candidateCount.enabled })

        keyClick(Qt.Key_Space)
        compare(imageInput.checked, false)
        compare(generator.selectedAssetIds.length, 0)
        tryVerify(function() { return candidateCount.enabled })
        compare(candidateCount.currentIndex, 0)
        compare(projectController.aiGenerationTasks.length, 0)
        generator.close()
        assets.close()
    }
    function test_contextPreviewContainsOnlySelectedInputs() {
        let dialog = openWithImage()
        let snapshot = projectController.visualGenerationSnapshot(reference, {
            includeDescription: true,
            includeScene: true,
            includeShots: false,
            includeScript: false,
            includeBible: false,
            assetIds: [dialog.selectedId]
        })
        verify(snapshot.valid)
        compare(snapshot.selectedAssets.length, 1)
        compare(snapshot.sourceManifest.length, 3)
        compare(snapshot.contextOptions.assetIds[0], dialog.selectedId)
        dialog.close()
    }
    function test_compareTwoImagesSideBySide() {
        let dialog = openWithImage()
        const firstId = dialog.selectedId
        verify(projectController.importVisualImage(dialog.baseline, visualImageFixture, {}))
        dialog.refresh()
        const assets = dialog.baseline.reference.assets
        compare(assets.length, 2)
        const secondId = assets.find(function(asset) { return asset.id !== firstId }).id
        const selection = findChild(dialog, "visualAssetCompareSelection")
        verify(selection)
        selection.currentIndex = selection.model.findIndex(function(asset) { return asset.id === secondId })
        selection.activated(selection.currentIndex)
        tryCompare(findChild(dialog, "visualAssetComparisonPreview"), "status", Image.Ready, 5000)
        verify(findChild(dialog, "visualAssetPreview").status === Image.Ready)
        compare(dialog.compareId, secondId)
        dialog.close()
    }
    function test_splitSharedReferenceBeforeReplacingForOneShot() {
        verify(projectController.createShot(projectController.scenes[0].id))
        verify(projectController.createShot(projectController.scenes[0].id))
        const firstShotId = projectController.shots[0].id
        const secondShotId = projectController.shots[1].id
        verify(projectController.setVisualReferenceShot(reference, firstShotId, true))
        verify(projectController.setVisualReferenceShot(reference, secondShotId, true))
        verify(projectController.importVisualImage(
            projectController.visualReferenceSnapshot(reference), visualImageFixture, {}))
        let original = projectController.visualReferenceSnapshot(reference).reference
        verify(projectController.adoptVisualImage(
            projectController.visualReferenceSnapshot(reference), original.assets[0].id))

        const referenceCard = host.visualReferencesView.itemAt(0)
        const splitButton = findChild(referenceCard, "splitVisualReference_" + reference)
        verify(splitButton)
        splitButton.clicked()
        const splitDialog = referenceCard.splitDialog
        verify(splitDialog)
        tryCompare(splitDialog, "opened", true)
        const selection = findChild(splitDialog, "visualReferenceSplitShotSelection")
        compare(selection.count, 2)
        selection.currentIndex = 1
        findChild(splitDialog, "confirmVisualReferenceSplit").clicked()
        tryCompare(splitDialog, "opened", false)

        const independent = projectController.visualReferences.find(function(item) {
            return item.id !== reference
        })
        verify(independent)
        compare(projectController.visualReferenceSnapshot(reference).reference.shotIds.join(","), firstShotId)
        compare(projectController.visualReferenceSnapshot(independent.id).reference.shotIds.join(","), secondShotId)
        compare(projectController.visualReferenceSnapshot(reference).reference.assets[0].status, "accepted")
        compare(projectController.visualReferenceSnapshot(independent.id).reference.assets[0].status, "accepted")

        verify(projectController.importVisualImage(
            projectController.visualReferenceSnapshot(independent.id), visualImageFixture, {}))
        let isolated = projectController.visualReferenceSnapshot(independent.id).reference
        verify(projectController.adoptVisualImage(
            projectController.visualReferenceSnapshot(independent.id), isolated.assets[1].id))
        compare(projectController.visualReferenceSnapshot(reference).reference.assets.length, 1)
        compare(projectController.visualReferenceSnapshot(reference).reference.assets[0].status, "accepted")
        isolated = projectController.visualReferenceSnapshot(independent.id).reference
        compare(isolated.assets[0].status, "archived")
        compare(isolated.assets[1].status, "accepted")
    }
}
