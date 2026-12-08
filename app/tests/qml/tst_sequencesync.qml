import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequenceSyncWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    Component { id: main; SceneForgeApp.Main { visible: true; width: 800; height: 620 } }
    function control(item, name) {
        var found = findChild(item, name); if (found) return found
        if (item.objectName === name) return item
        for (var child of (item.children || [])) { found = control(child, name); if (found) return found }
        return null
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function field(d, name) { var item = control(d.contentItem, name); verify(item !== null, name); return item }
    function init() {
        failOnWarning(/file:.*Sequence.*Dialog.qml/)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/sync-" + Date.now() + "-" + Math.random()))
        verify(projectController.createProject("同步", "", "series"))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); verify(version.length > 0)
        verify(projectController.addEditSequenceTrack(snapshot(), "graphic", "标题"))
        var track = snapshot().sequence.graphicTracks[0].id
        for (var start of [25,100]) verify(projectController.saveEditSequenceGraphic(snapshot(), track, "", {
            alignment:"center",bold:false,color:"#FFFF0000",end:String(start+50),fontFamily:"",fontSize:.08,height:1,
            kind:"rectangle",mode:"frames",name:"片段"+start,start:String(start),text:"",width:1,x:0,y:0}))
        appWindow = main.createObject(null); verify(appWindow !== null)
        appWindow.requestActivate(); tryCompare(appWindow, "active", true)
    }
    function cleanup() {
        if (appWindow) { appWindow.destroy(); appWindow = null }
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 5000)
        verify(projectController.closeProject())
    }
    function editor() {
        var manager = findChild(appWindow, "sequenceManagerDialog"); manager.showManager(version); tryCompare(manager, "opened", true)
        control(manager.contentItem, "openSequenceSync").clicked()
        var d = findChild(appWindow, "sequenceSyncDialog"); tryCompare(d, "opened", true); verify(d.report.ready, d.localError); return d
    }
    function apply(d) {
        field(d, "previewSequenceSync").clicked(); verify(d.impact.ready && d.impact.canApply, d.localError)
        field(d, "confirmSequenceSync").checked = true; field(d, "applySequenceSync").clicked(); verify(!d.stale, d.localError)
    }
    function create(d) {
        var list = field(d, "sequenceSyncMembers"); list.forceActiveFocus(); tryCompare(list, "activeFocus", true)
        list.currentIndex = 0; keyClick(Qt.Key_Space); list.currentIndex = 1; keyClick(Qt.Key_Space); compare(d.selectedIds.length, 2)
        field(d, "sequenceSyncName").text = "字幕标题同步"; compare(d.referenceId, d.references[0].id); apply(d)
        compare(snapshot().sequence.syncGroups.length, 1)
    }
    function test_previewUnlinkRestoreAndHistory() {
        var d = editor(), original = JSON.stringify(snapshot().sequence)
        d.choose(d.report.items[0].id, true); field(d, "previewSequenceSync").clicked(); verify(!d.impact.ready)
        d.choose(d.report.items[1].id, true); field(d, "previewSequenceSync").clicked(); verify(d.impact.ready, d.localError)
        compare(JSON.stringify(snapshot().sequence), original)
        field(d, "confirmSequenceSync").checked = true; field(d, "sequenceSyncName").text = "修改名称"
        verify(!d.impact.ready && !field(d, "confirmSequenceSync").checked)
        d.close(); compare(JSON.stringify(snapshot().sequence), original)
        d = editor(); create(d)
        var baseline = snapshot(), clips = baseline.sequence.graphicTracks[0].clips, first = clips[0].id
        var move = projectController.previewEditSequenceMove(baseline, [first], "5"); compare(move.moved, 2)
        verify(projectController.applyEditSequenceMove(baseline, [first], "5", move.confirmation)); verify(d.stale)
        d.refresh(); field(d, "sequenceSyncOperation").currentIndex = 2; apply(d)
        var savedGroup = JSON.stringify(snapshot().sequence.syncGroups[0].members)
        baseline = snapshot(); move = projectController.previewEditSequenceMove(baseline, [first], "10"); compare(move.moved, 1)
        verify(projectController.applyEditSequenceMove(baseline, [first], "10", move.confirmation))
        d.refresh(); field(d, "sequenceSyncOperation").currentIndex = 1
        verify(d.selectedGroup.members.some(function(item) { return item.status === "drifted" }))
        // 选择没有独立移动的第二项为参照，恢复第一项的时间关系。
        var reference = field(d, "sequenceSyncReference"); reference.forceActiveFocus(); tryCompare(reference, "activeFocus", true)
        keyClick(Qt.Key_End); compare(d.referenceId, d.references[1].id); apply(d)
        compare(JSON.stringify(snapshot().sequence.syncGroups[0].members), savedGroup)
        compare(snapshot().sequence.graphicTracks[0].clips[0].start.numerator, "6")
        compare(snapshot().sequence.graphicTracks[0].clips[0].start.denominator, "5")
        verify(projectController.undoEditSequence(snapshot())); d.refresh(); field(d, "sequenceSyncOperation").currentIndex = 1
        verify(d.selectedGroup.members.some(function(item) { return item.status === "drifted" }))
        verify(projectController.redoEditSequence(snapshot())); d.refresh(); field(d, "sequenceSyncOperation").currentIndex = 1
        verify(d.selectedGroup.members.every(function(item) { return item.status === "aligned" }))
        var saved = JSON.stringify(snapshot().sequence), path = projectController.currentProjectPath
        d.close(); verify(projectController.closeProject() && projectController.openProject(path)); compare(JSON.stringify(snapshot().sequence), saved)
    }
    function test_missingLockedRebaseAndFocus() {
        var d = editor(); create(d); var first = snapshot().sequence.graphicTracks[0].clips[0].id
        verify(projectController.setEditSequenceLocked(snapshot(), first, true)); verify(d.stale && !d.impact.ready)
        d.refresh(); field(d, "sequenceSyncOperation").currentIndex = 2; field(d, "previewSequenceSync").clicked()
        verify(!d.impact.ready && d.localError.length > 0)
        verify(projectController.setEditSequenceLocked(snapshot(), first, false)); verify(projectController.removeEditSequenceClip(snapshot(), first, true))
        d.refresh(); field(d, "sequenceSyncOperation").currentIndex = 1
        verify(d.selectedGroup.members.some(function(item) { return item.status === "missing" }))
        field(d, "previewSequenceSync").clicked(); verify(!d.impact.ready)
        field(d, "sequenceSyncOperation").currentIndex = 4; compare(d.selectedIds.length, 1)
        verify(d.selectedIds.indexOf(first) < 0, "缺失成员不得成为无法取消的新基准选择")
        verify(projectController.undoEditSequence(snapshot())); d.refresh(); field(d, "sequenceSyncOperation").currentIndex = 4
        compare(d.selectedIds.length, 2); compare(d.referenceId, d.selectedGroup.referenceId)
        field(d, "sequenceSyncName").text = "重新核对同步"; field(d, "previewSequenceSync").clicked(); verify(d.impact.ready, d.localError)
        for (var name of ["sequenceSyncOperation", "sequenceSyncGroup", "sequenceSyncStates", "sequenceSyncName", "sequenceSyncMembers", "sequenceSyncReference", "sequenceSyncDifferences", "confirmSequenceSync"]) {
            var item = field(d, name); item.forceActiveFocus(); tryCompare(item, "activeFocus", true)
            verify(accessibilityTestProbe.accessibleState(item).name.length > 0, name)
            tryVerify(function() { var point = item.mapToItem(d.contentItem, 0, 0); return point.y >= -1 && point.y + item.height <= d.contentItem.height + 1 }, 3000)
        }
        waitForRendering(appWindow.contentItem)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-sync.png").saved)
        var confirmation = field(d, "confirmSequenceSync"); confirmation.forceActiveFocus()
        wait(100)
        var point = confirmation.mapToItem(d.contentItem, 0, 0)
        verify(point.y >= -1 && point.y + confirmation.height <= d.contentItem.height + 1)
        verify(accessibilityTestProbe.captureWindow(appWindow, documentImportScreenshotPath + ".sequence-sync-confirmation.png").saved)
        apply(d); compare(snapshot().sequence.syncGroups[0].name, "重新核对同步")
        field(d, "sequenceSyncOperation").currentIndex = 5; apply(d); verify(!snapshot().sequence.syncGroups || snapshot().sequence.syncGroups.length === 0)
        verify(projectController.undoEditSequence(snapshot())); compare(snapshot().sequence.syncGroups.length, 1)
        findChild(appWindow, "sequenceManagerDialog").close(); tryCompare(d, "visible", false)
        d = editor(); verify(projectController.createEpisode("下一集")); tryCompare(d, "visible", false)
    }
    function test_groupAndReferenceKeyboardSelection() {
        var track = snapshot().sequence.graphicTracks[0].id
        for (var start of [200,275]) verify(projectController.saveEditSequenceGraphic(snapshot(), track, "", {
            alignment:"center",bold:false,color:"#FFFF0000",end:String(start+50),fontFamily:"",fontSize:.08,height:1,
            kind:"rectangle",mode:"frames",name:"片段"+start,start:String(start),text:"",width:1,x:0,y:0}))
        var d = editor(); create(d)
        d.choose(d.report.items[2].id, true); d.choose(d.report.items[3].id, true)
        field(d, "sequenceSyncName").text = "第二组"; apply(d)
        compare(snapshot().sequence.syncGroups.length, 2)
        field(d, "sequenceSyncOperation").currentIndex = 4
        var groups = field(d, "sequenceSyncGroup"); groups.forceActiveFocus(); tryCompare(groups, "activeFocus", true)
        keyClick(Qt.Key_End); compare(d.selectedGroup.name, "第二组")
        compare(d.selectedIds.join(","), [d.report.items[2].id,d.report.items[3].id].join(","))
        var reference = field(d, "sequenceSyncReference"); reference.forceActiveFocus(); tryCompare(reference, "activeFocus", true)
        keyClick(Qt.Key_End); compare(d.referenceId, d.report.items[3].id)
        field(d, "sequenceSyncName").text = "核对第二组"; apply(d)
        var saved = snapshot().sequence.syncGroups
        compare(saved[0].name, "字幕标题同步"); compare(saved[1].name, "核对第二组")
        compare(saved[1].referenceId, d.report.items[3].id)
    }
}
