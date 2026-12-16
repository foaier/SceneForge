import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "TrustRightsWorkflow"
    when: windowShown
    property var appWindow: null
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1000; height: 760 } }
    function control(item, name) { return findChild(item, name) }
    function edit(item, value) { item.remove(0, item.length); item.insert(0, value); item.textEdited() }
    function init() {
        failOnWarning(/TrustRightsDialog/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/trust-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("来源与权利", "", "series"))
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function openManager() {
        findChild(appWindow, "openTrustRights").triggered()
        var dialog = findChild(appWindow, "trustRightsDialog"); tryCompare(dialog, "opened", true)
        dialog.load("project:" + projectController.currentProjectId)
        return dialog
    }
    function save(dialog) { control(dialog.contentItem, "trustSave").clicked(); compare(dialog.localError, ""); verify(!dialog.dirty) }
    function test_rightsFieldsReviewAndReopen() {
        var dialog = openManager()
        edit(control(dialog.contentItem, "trustField_owner"), "用户声明的所有者")
        edit(control(dialog.contentItem, "trustField_evidenceNote"), "线下许可说明")
        edit(control(dialog.contentItem, "trustField_regions"), "仅本地区")
        edit(control(dialog.contentItem, "trustField_restrictions"), "不可商业转售")
        var status = control(dialog.contentItem, "trustRightsStatus"); status.currentIndex = 1; status.activated(1)
        save(dialog)
        compare(dialog.asset.userDeclaration.status, "confirmed"); verify(dialog.asset.needsReview)
        control(dialog.contentItem, "trustAcknowledge").clicked(); compare(dialog.localError, ""); verify(!dialog.asset.needsReview)
        edit(control(dialog.contentItem, "trustField_validUntil"), "2000-01-01"); save(dialog)
        verify(dialog.asset.needsReview); compare(dialog.asset.rightsWarnings[0].status, "expired")
        verify(dialog.history.length >= 3)
        var key = dialog.selectedKey, path = projectController.currentProjectPath
        dialog.close(); verify(projectController.closeProject()); verify(projectController.openProject(path))
        dialog.showManager(key); tryCompare(dialog, "opened", true)
        compare(control(dialog.contentItem, "trustField_owner").text, "用户声明的所有者")
        compare(control(dialog.contentItem, "trustField_regions").text, "仅本地区")
    }
    function test_invalidCycleAndStaleDraft() {
        var dialog = openManager(), source = control(dialog.contentItem, "trustSourceChoice")
        source.currentIndex = dialog.assets.findIndex(item => item.key === dialog.selectedKey)
        control(dialog.contentItem, "trustAddSource").clicked(); control(dialog.contentItem, "trustSave").clicked()
        verify(dialog.localError.indexOf("循环") >= 0 && dialog.dirty)
        control(dialog.contentItem, "trustReload").clicked()
        var stale = projectController.trustAssetSnapshot(dialog.selectedKey)
        var values = Object.assign({}, stale.asset.userDeclaration, {owner: "另一窗口更新"})
        verify(projectController.saveTrustRights(stale, values), projectController.errorMessage)
        edit(control(dialog.contentItem, "trustField_notes"), "保留我的输入")
        control(dialog.contentItem, "trustSave").clicked(); verify(dialog.localError.indexOf("已变化") >= 0)
        compare(control(dialog.contentItem, "trustField_notes").text, "保留我的输入")
    }
    function test_keyboardNamesAndFocusVisibility() {
        var dialog = openManager()
        appWindow.width = 900; appWindow.height = 620
        for (var name of ["trustAssetChoice", "trustRightsStatus", "trustCommercialUse", "trustOrigin", "trustField_owner", "trustField_evidenceNote", "trustField_generatedAt"]) {
            var item = control(dialog.contentItem, name), state = accessibilityTestProbe.accessibleState(item)
            verify(state.name.length > 0 && state.focusable, name)
        }
        var lastField = control(dialog.contentItem, "trustField_generatedAt")
        lastField.forceActiveFocus(Qt.TabFocusReason); wait(150)
        var point = lastField.mapToItem(dialog.contentItem, 0, 0)
        verify(point.y >= 0 && point.y + lastField.height < dialog.contentItem.height - 30, "焦点字段被裁剪")
        keyClick(Qt.Key_Tab); verify(!lastField.activeFocus)
        waitForRendering(appWindow.contentItem)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".trust-rights.png")
        keyClick(Qt.Key_Escape); tryCompare(dialog, "visible", false)
    }
    function test_importedCredentialClaimsAndOfflineCheck() {
        verify(projectController.createScene())
        verify(projectController.createVisualReference(projectController.scenes[0].id))
        var reference = projectController.visualReferences[0].id
        verify(projectController.importVisualImage(projectController.visualReferenceSnapshot(reference), Qt.resolvedUrl("../fixtures/c2pa/C.jpg"), {}), projectController.errorMessage)
        var imageAsset = projectController.trustAssets.find(item => item.kind === "image")
        verify(!!imageAsset)
        var dialog = openManager(); dialog.load(imageAsset.key)
        findChild(dialog.contentItem, "trustInspectCredential").clicked()
        tryCompare(projectController.credentialInspector, "busy", false, 60000)
        compare(projectController.credentialInspector.result.state, "recognized", projectController.credentialInspector.result.message)
        compare(projectController.credentialInspector.result.signatureStatus, "validated")
        compare(projectController.credentialInspector.result.certificateTrust, "not_established")
        dialog.load(imageAsset.key)
        compare(dialog.asset.credential.state, "recognized")
        verify(dialog.history.some(item => item.scope === "trust_credential"))
    }
}
