import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml" as SceneForgeApp

TestCase {
    name: "SequencePositionWorkflow"
    when: windowShown
    property var host: null
    Component {
        id: hostComponent
        ApplicationWindow {
            visible: true; width: 780; height: 720
            property alias editor: editor
            property alias store: store
            QtObject {
                id: store
                property bool audioIoBusy: false
                property string errorMessage: ""
                property var savedChanges: ({})
                function editSequenceGroups(baseline) { return {ready:true, groups:[]} }
                function convertSequencePosition(text, numerator, denominator, fromMode, toMode) {
                    return projectController.convertSequencePosition(text, numerator, denominator, fromMode, toMode)
                }
                function changeEditSequenceClip(baseline, id, changes) { savedChanges = changes; return true }
            }
            SceneForgeApp.SequenceClipDialog { id: editor; projects: store }
        }
    }
    function field(name) { var result = findChild(host.editor, name); verify(result !== null, name); return result }
    function init() {
        failOnWarning(/file:.*SequenceClipDialog.qml/)
        host = hostComponent.createObject(null); verify(host !== null)
    }
    function cleanup() { if (host) host.destroy(); host = null }
    function openVideo(numerator, denominator) {
        var rate = {numerator:numerator, denominator:denominator}
        host.editor.showClip({sequence:{frameRate:rate}}, {id:"video", sourceRate:rate,
            sourceIn:1799, sourceOut:1801, startFrame:17982, sourceFrameCount:18000}, "video")
        tryCompare(host.editor, "opened", true)
    }
    function choose(index) { var mode = field("sequencePositionMode"); mode.currentIndex = index; mode.activated(index) }
    function test_dfSwitchAndSave() {
        openVideo(30000, 1001); compare(field("sequencePositionMode").count, 3); choose(2)
        compare(field("sequenceClipIn").text, "00:00:59;29")
        compare(field("sequenceClipOut").text, "00:01:00;03")
        compare(field("sequenceClipStart").text, "00:10:00;00")
        waitForRendering(host.contentItem)
        verify(accessibilityTestProbe.captureWindow(host, documentImportScreenshotPath + ".timecode.png").saved)
        choose(1); compare(field("sequenceClipStart").text, "00:09:59:12")
        choose(0); compare(field("sequenceClipOut").text, "1801")
        choose(2); field("sequenceClipIn").text = "00:01:00;02"
        field("saveSequenceClip").clicked(); tryCompare(host.editor, "visible", false)
        compare(host.store.savedChanges.sourceIn, "1800"); compare(host.store.savedChanges.sourceOut, "1801")
        compare(host.store.savedChanges.start, "17982")
    }
    function test_invalidDropKeepsDraftAndMode() {
        openVideo(60000, 1001); choose(2)
        field("sequenceClipIn").text = "00:01:00;02"
        var out = field("sequenceClipOut").text
        field("saveSequenceClip").clicked(); verify(host.editor.visible); verify(host.editor.localError.length > 0)
        compare(JSON.stringify(host.store.savedChanges), "{}")
        choose(0); compare(host.editor.positionMode, "df"); compare(field("sequencePositionMode").currentIndex, 2)
        compare(field("sequenceClipIn").text, "00:01:00;02"); compare(field("sequenceClipOut").text, out)
        field("sequenceClipIn").text = "00:01:00;04"; choose(0)
        compare(field("sequenceClipIn").text, "3600")
    }
    function test_filmNoDfAndAccessibleMode() {
        openVideo(24000, 1001); compare(field("sequencePositionMode").count, 2)
        var mode = field("sequencePositionMode"); verify(accessibilityTestProbe.accessibleState(mode).name.length > 0)
        host.requestActivate(); tryCompare(host, "active", true)
        mode.forceActiveFocus(); tryCompare(mode, "activeFocus", true); keyClick(Qt.Key_Down)
        // 显式激活选项，键盘焦点与模式转换分别验证。
        choose(1); compare(host.editor.positionMode, "ndf")
        verify(field("sequenceClipIn").text.indexOf(";") < 0)
    }
    function test_audioKeepsSampleUnits() {
        host.editor.showClip({sequence:{frameRate:{numerator:30000, denominator:1001}}},
            {id:"audio", sourceIn:4411, sourceOut:8820, startSample:48001, sourceSampleRate:44100, sourceSampleCount:10000}, "audio")
        tryCompare(host.editor, "opened", true); verify(!field("sequencePositionMode").visible)
        field("saveSequenceClip").clicked(); tryCompare(host.editor, "visible", false)
        compare(host.store.savedChanges.sourceIn, "4411"); compare(host.store.savedChanges.start, "48001")
    }
}
