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
        failOnWarning(/file:.*VisualAssetsDialog.qml/)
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
}
