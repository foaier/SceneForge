import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "DocumentExportKeyboardWorkflow"
    when: windowShown
    property var appWindow: null

    Component {
        id: windowComponent
        ApplicationWindow {
            visible: true
            width: 900
            height: 620
            property var exportBackend: documentExportController
            SceneForgeApp.DocumentExportDialog {
                exporter: exportBackend
                projects: projectController
            }
        }
    }

    function init() {
        failOnWarning(/file:.*DocumentExportDialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/export-keyboard-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("导出键盘验证", "", "series"))
        verify(projectController.updateDraftField("scriptText", "当前剧本保留不变"))
        appWindow = windowComponent.createObject(null)
        verify(appWindow !== null)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)
    }

    function cleanup() {
        documentExportController.cancel()
        slowDocumentExportController.cancel()
        if (projectController.hasOpenProject) {
            projectController.markSaved()
            verify(projectController.closeProject())
        }
        if (appWindow !== null) {
            appWindow.destroy()
            appWindow = null
        }
    }

    function visualChild(item, name) {
        if (!item) return null
        if (item.objectName === name) return item
        var children = item.children || []
        for (var i = 0; i < children.length; ++i) {
            var found = visualChild(children[i], name)
            if (found) return found
        }
        return null
    }

    function control(dialog, name) {
        return findChild(dialog, name) || visualChild(dialog.contentItem, name)
    }

    function openExport() {
        var dialog = findChild(appWindow, "documentExportDialog")
        dialog.open()
        tryCompare(dialog, "opened", true)
        tryCompare(control(dialog, "exportFormat"), "activeFocus", true)
        return dialog
    }

    function tabTo(dialog, name, backwards) {
        var target = control(dialog, name)
        verify(target !== null, name)
        var visited = []
        for (var i = 0; i < 90 && !target.activeFocus; ++i) {
            var focused = appWindow.activeFocusItem
            var description = focused ? focused.objectName || focused.toString() : "无焦点"
            if (visited.indexOf(description) < 0) visited.push(description)
            keyClick(backwards ? Qt.Key_Backtab : Qt.Key_Tab, backwards ? Qt.ShiftModifier : Qt.NoModifier)
        }
        verify(target.activeFocus, "Tab 必须能到达 " + name + "，实际经过：" + visited.join(" → "))
        return target
    }

    function nextChoice(combo, steps) {
        keyClick(Qt.Key_Space)
        tryCompare(combo.popup, "visible", true)
        for (var i = 0; i < (steps === undefined ? 1 : steps); ++i) keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Return)
        tryCompare(combo.popup, "visible", false)
    }

    function previewAndAcknowledge(dialog, backend) {
        tabTo(dialog, "prepareDocumentExport")
        keyClick(Qt.Key_Space)
        compare(backend.state, "preview")
        tryCompare(control(dialog, "exportContentPreview"), "activeFocus", true)
        compare(control(dialog, "saveDocumentExport").enabled, false)
        tabTo(dialog, "exportAcknowledgement")
        keyClick(Qt.Key_Space)
        compare(backend.canExport, true)
    }

    function test_notesNavigationAndPrivacy() {
        var dialog = openExport()
        var includeNotes = tabTo(dialog, "exportIncludeNotes")
        keyClick(Qt.Key_Space)
        compare(includeNotes.checked, true)
        var notes = tabTo(dialog, "exportNotes")
        keyClick(Qt.Key_N)
        keyClick(Qt.Key_Return)
        keyClick(Qt.Key_K)
        var text = notes.text
        verify(text.indexOf("\n") >= 0)
        keyClick(Qt.Key_Tab)
        tryCompare(control(dialog, "closeDocumentExport"), "activeFocus", true)
        compare(notes.text, text)
        keyClick(Qt.Key_Backtab, Qt.ShiftModifier)
        tryCompare(notes, "activeFocus", true)
        previewAndAcknowledge(dialog, documentExportController)
        verify(documentExportController.previewText.indexOf(text) >= 0)
        tabTo(dialog, "exportSettingsTab")
        keyClick(Qt.Key_Space)
        tabTo(dialog, "exportIncludeNotes")
        keyClick(Qt.Key_Space)
        compare(dialog.dirty, true)
        compare(documentExportController.acknowledged, false)
        compare(documentExportController.canExport, false)
        previewAndAcknowledge(dialog, documentExportController)
        verify(documentExportController.previewText.indexOf(text) < 0)
        compare(projectController.scriptText, "当前剧本保留不变")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }

    function test_formatNoticeMatchesSelectedExportFormat() {
        var dialog = openExport()
        var format = control(dialog, "exportFormat")
        var notice = control(dialog, "exportFormatNotice")
        verify(notice !== null)

        format.currentIndex = 0
        verify(notice.text.indexOf("PDF 用于阅读和打印") >= 0)
        verify(notice.text.indexOf("Fountain/FDX") >= 0)

        format.currentIndex = 1
        verify(notice.text.indexOf("DOCX 是可继续编辑") >= 0)
        verify(notice.text.indexOf("PDF/UA") < 0)

        format.currentIndex = 2
        verify(notice.text.indexOf("Fountain 是基于纯文本") >= 0)
        verify(notice.text.indexOf("FDX 当前支持") < 0)

        format.currentIndex = 3
        verify(notice.text.indexOf("FDX 当前支持基础剧本结构交换") >= 0)
        verify(notice.text.indexOf("Final Draft 图形界面往返兼容性验证") >= 0)
        verify(notice.text.indexOf("FDX 尚未接入") < 0)

        dialog.close()
    }

    function test_manyEpisodesFocusAndSelectedVersion() {
        for (var i = 2; i <= 14; ++i) verify(projectController.createEpisode("第 " + i + " 集"))
        verify(projectController.updateDraftField("scriptText", "LAST_ORIGINAL_SENTINEL"))
        verify(projectController.createScriptVersion("English", "translation"))
        var version = projectController.scriptVersions[projectController.scriptVersions.length - 1]
        verify(projectController.updateScriptVersionBlock(version.id, version.blocks[0].id, "TRANSLATED_KEYBOARD_SENTINEL"))
        var episodeId = projectController.currentEpisodeId
        var dialog = openExport()
        nextChoice(tabTo(dialog, "exportScope"))
        compare(control(dialog, "exportScope").currentIndex, 1)
        var scroll = control(dialog, "exportSettingsScroll")
        tryVerify(function() { return scroll.contentItem.contentHeight > scroll.height * 2 })
        var selector = tabTo(dialog, "exportVersion_" + episodeId)
        tryVerify(function() {
            var top = selector.mapToItem(scroll, 0, 0).y
            return top >= -1 && top + selector.height <= scroll.height + 1
        }, 3000, "长列表中的版本选择必须随焦点滚动到可见区域")
        tryVerify(function() { return scroll.contentItem.contentY > 0 })
        var versionIndex = selector.model.findIndex(item => item.id === version.id)
        verify(versionIndex > 0)
        nextChoice(selector, versionIndex)
        compare(dialog.versionIds[episodeId], version.id)
        grabImage(appWindow.contentItem).save(documentImportScreenshotPath + ".export-keyboard.png")
        previewAndAcknowledge(dialog, documentExportController)
        compare(documentExportController.selections.length, 14)
        compare(documentExportController.selections[13].versionId, version.id)
        verify(documentExportController.previewText.indexOf("TRANSLATED_KEYBOARD_SENTINEL") >= 0)
        verify(documentExportController.previewText.indexOf("LAST_ORIGINAL_SENTINEL") < 0)
        tabTo(dialog, "exportSettingsTab")
        keyClick(Qt.Key_Space)
        tabTo(dialog, "exportFormat")
        tryCompare(scroll.contentItem, "contentY", 0)
        keyClick(Qt.Key_Space)
        keyClick(Qt.Key_Escape)
        compare(dialog.visible, true)
        compare(documentExportController.state, "preview")
    }

    function test_fileDialogEscapeReturnsToExport() {
        var dialog = openExport()
        previewAndAcknowledge(dialog, documentExportController)
        var chooser = control(dialog, "exportFileDialog")
        // 测试使用同一个保存入口的 Qt 对话框，避免操作系统对话框截获测试按键。
        chooser.options = FileDialog.DontUseNativeDialog
        chooser.currentFolder = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        tabTo(dialog, "saveDocumentExport")
        keyClick(Qt.Key_Space)
        tryCompare(chooser, "visible", true)
        keyClick(Qt.Key_Escape)
        tryCompare(chooser, "visible", false)
        compare(dialog.visible, true)
        compare(documentExportController.state, "preview")
        tryCompare(control(dialog, "saveDocumentExport"), "activeFocus", true)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }

    function test_escapeCancelsRunningExport() {
        appWindow.exportBackend = slowDocumentExportController
        var dialog = openExport()
        previewAndAcknowledge(dialog, slowDocumentExportController)
        var output = "file:///" + documentExportDirectory.replace(/\\/g, "/") + "/keyboard-cancel-" + Date.now() + ".pdf"
        verify(slowDocumentExportController.exportTo(output))
        compare(slowDocumentExportController.state, "rendering")
        tryCompare(control(dialog, "closeDocumentExport"), "activeFocus", true)
        compare(control(dialog, "prepareDocumentExport").enabled, false)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(slowDocumentExportController.state, "cancelled")
        compare(slowDocumentExportController.canExport, false)
        compare(projectController.scriptText, "当前剧本保留不变")
        wait(120)
        compare(slowDocumentExportController.state, "cancelled")
        compare(slowDocumentExportController.outputUrl.toString(), "")
    }

    function test_invalidDestinationKeepsPreviewAndFocus() {
        var dialog = openExport()
        previewAndAcknowledge(dialog, documentExportController)
        var preview = documentExportController.previewText
        var chooser = control(dialog, "exportFileDialog")
        chooser.options = FileDialog.DontUseNativeDialog
        chooser.currentFolder = "file:///" + documentExportDirectory.replace(/\\/g, "/")
        tabTo(dialog, "saveDocumentExport")
        keyClick(Qt.Key_Space)
        tryCompare(chooser, "visible", true)
        // 模拟选择后目标目录已不可用的边界，仍通过实际保存入口调用控制器。
        chooser.selectedFile = chooser.currentFolder + "/missing-export-directory/out.pdf"
        chooser.close()
        chooser.accepted()
        tryVerify(function() { return documentExportController.errorMessage.length > 0 })
        compare(dialog.visible, true)
        compare(documentExportController.state, "preview")
        compare(documentExportController.previewText, preview)
        compare(documentExportController.outputUrl.toString(), "")
        tryCompare(control(dialog, "saveDocumentExport"), "activeFocus", true)
        compare(projectController.scriptText, "当前剧本保留不变")
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
    }
}
