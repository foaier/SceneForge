import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "graphicAnimationDialog"
    required property var projects
    property var baseline: ({})
    property string clipId: ""
    property var report: ({})
    property var animation: null
    property var impact: ({})
    property string localError: ""
    property bool stale: false
    readonly property bool editable: Boolean(report.ready) && !report.locked && !stale && !projects.audioIoBusy
    readonly property string parameter: ((report.specs || [])[parameterChoice.currentIndex] || {}).key || ""
    readonly property var curve: animation && parameter ? animation.parameters[parameter] : ({value:0, keys:[]})
    signal saved()
    signal playbackRequested(var baseline, int frame)
    title: qsTr("图形动画与关键帧"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(800, parent.width - 32); height: Math.min(880, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); confirm.checked = false; localError = "" }
    function showEditor(value, id) {
        baseline = value; clipId = id; report = projects.editGraphicAnimation(value, id); stale = !report.ready
        animation = report.ready ? JSON.parse(JSON.stringify(report.animation)) : null
        parameterChoice.currentIndex = (report.specs || []).length ? 0 : -1
        frame.text = String(report.firstFrame || 0); loadParameter(); invalidate(); localError = report.error || ""; open()
    }
    function loadParameter() { numericValue.text = String(curve.value); keys.currentIndex = -1; interpolation.currentIndex = 0 }
    function values() { return {clipId:clipId, animation:animation} }
    function refresh() { showEditor(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || ""), clipId) }
    function change(op) {
        var result = projects.changeGraphicAnimation(baseline, values(), {operation:op, parameter:parameter, frame:frame.text,
            index:String(keys.currentIndex), value:numericValue.text.trim().length ? Number(numericValue.text) : NaN,
            interpolation:["linear", "hold", "smooth"][interpolation.currentIndex]})
        if (!result.ready) { invalidate(); localError = result.error; return }
        var selected = keys.currentIndex
        animation = result.animation; keys.currentIndex = op === "removeKey" ? -1 : selected; invalidate()
    }
    function setEnabled(value) { var next = JSON.parse(JSON.stringify(animation)); next.enabled = value; animation = next; invalidate() }
    function preview() { confirm.checked = false; impact = projects.previewGraphicAnimation(baseline, values()); localError = impact.error || "" }
    function apply() {
        if (!editable || !confirm.checked || !impact.canApply) return
        if (!projects.applyGraphicAnimation(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
        refresh(); saved()
    }
    Connections { target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; dialog.invalidate() } }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() { if (dialog.visible && (dialog.baseline.root !== dialog.projects.currentProjectPath || dialog.baseline.projectId !== dialog.projects.currentProjectId)) dialog.close() }
    }
    Connections { target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) } }
    contentItem: ScrollView {
        id: scroll; clip: true; contentWidth: availableWidth
        ColumnLayout { width: scroll.availableWidth; spacing: 8
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("%1 · 序列帧 [%2, %3)。缩放和旋转以基础图形框中心为轴，位移使用画幅比例。轨道顺序决定遮挡。%4")
                    .arg(dialog.report.name || "").arg(dialog.report.firstFrame || 0).arg(dialog.report.endFrame || 0).arg(dialog.report.locked ? qsTr("此内容已锁定。") : "") }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("关键帧以内容局部时间保存；裁剪保留原来的动画，移动不重启。范围外保持最近关键帧值。修改所选关键帧可保留其精确时间；新增关键帧使用下方序列帧号。") }
            CheckBox { objectName: "graphicAnimationEnabled"; text: qsTr("启用动画"); Accessible.name: text
                enabled: dialog.editable && Boolean(dialog.animation); checked: Boolean(dialog.animation && dialog.animation.enabled); onClicked: dialog.setEnabled(checked) }
            Flow { Layout.fillWidth: true; spacing: 8
                Button { objectName: "removeGraphicAnimation"; text: qsTr("移除动画草稿"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.animation); onClicked: { dialog.animation = null; dialog.invalidate() } }
                Button { objectName: "restoreGraphicAnimationDraft"; text: qsTr("载入已保存动画／默认动画"); Accessible.name: text; enabled: dialog.editable; onClicked: { dialog.animation = JSON.parse(JSON.stringify(dialog.report.animation)); dialog.loadParameter(); dialog.invalidate() } }
            }
            ColumnLayout { Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.animation)
                ComboBox { id: parameterChoice; objectName: "graphicAnimationParameter"; Layout.fillWidth: true; model: dialog.report.specs || []; textRole: "label"; Accessible.name: qsTr("动画参数"); onActivated: dialog.loadParameter() }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: dialog.parameter ? qsTr("允许范围 %1 至 %2。固定值仅在没有关键帧时使用。")
                    .arg(dialog.report.specs[parameterChoice.currentIndex].minimum).arg(dialog.report.specs[parameterChoice.currentIndex].maximum) : "" }
                TextField { id: numericValue; objectName: "graphicAnimationValue"; Layout.fillWidth: true; Accessible.name: qsTr("动画数值"); placeholderText: Accessible.name; onTextEdited: dialog.invalidate() }
                ComboBox { id: interpolation; objectName: "graphicAnimationInterpolation"; Layout.fillWidth: true; model: [qsTr("线性"),qsTr("保持"),qsTr("平滑")]; Accessible.name: qsTr("到下一关键帧的插值"); onActivated: dialog.invalidate() }
                TextField { id: frame; objectName: "graphicAnimationFrame"; Layout.fillWidth: true; Accessible.name: qsTr("新增关键帧的序列帧号"); placeholderText: Accessible.name; onTextEdited: dialog.invalidate() }
                Flow { Layout.fillWidth: true; spacing: 8
                    Button { objectName: "graphicAnimationSetBase"; text: qsTr("设置固定值"); Accessible.name: text; onClicked: dialog.change("setBase") }
                    Button { objectName: "graphicAnimationSetKey"; text: qsTr("在序列帧处新增／更新"); Accessible.name: text; onClicked: dialog.change("setKey") }
                    Button { objectName: "graphicAnimationUpdateKey"; text: qsTr("修正所选关键帧"); Accessible.name: text; enabled: keys.currentIndex >= 0; onClicked: dialog.change("updateKey") }
                    Button { objectName: "graphicAnimationRemoveKey"; text: qsTr("删除所选关键帧"); Accessible.name: text; enabled: keys.currentIndex >= 0; onClicked: dialog.change("removeKey") }
                }
                ListView { id: keys; objectName: "graphicAnimationKeys"; Layout.fillWidth: true; Layout.preferredHeight: 130; clip: true
                    // Reveal the whole key editor after ListView focuses its row.
                    onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { if (keys.activeFocus) FocusNavigation.reveal(keys) })
                    model: dialog.curve.keys; currentIndex: -1; activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("按内容局部时间排序的关键帧"); ScrollBar.vertical: ScrollBar {}
                    function select(index) { currentIndex = index; var k = dialog.curve.keys[index]; if (k) { numericValue.text = String(k.value); interpolation.currentIndex = ["linear","hold","smooth"].indexOf(k.interpolation) } }
                    Keys.onReturnPressed: select(currentIndex)
                    delegate: ItemDelegate { id: keyDelegate; required property var modelData; required property int index; width: keys.width; highlighted: ListView.isCurrentItem
                        text: qsTr("内容 %1/%2 秒 · 值 %3 · %4").arg(modelData.time.numerator).arg(modelData.time.denominator).arg(modelData.value)
                            .arg(modelData.interpolation === "linear" ? qsTr("线性") : modelData.interpolation === "hold" ? qsTr("保持") : qsTr("平滑"))
                        Accessible.name: text; onClicked: keys.select(index)
                        background: Rectangle { color: keyDelegate.highlighted ? "#4B4233" : "#27292D"; border.color: keyDelegate.activeFocus ? "#C49A57" : "transparent" }
                    }
                }
            }
            Button { objectName: "previewGraphicAnimation"; text: qsTr("预览动画修改差异"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: Boolean(dialog.impact.ready); text: dialog.impact.notice || "" }
            ListView { id: differences; Layout.fillWidth: true; Layout.preferredHeight: 150; visible: Boolean(dialog.impact.ready); model: dialog.impact.changes || []; clip: true
                activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("动画逐项差异"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { required property var modelData; width: differences.width
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；之后：") + modelData.after
                    contentItem: Label { text: parent.Accessible.name; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                }
            }
            CheckBox { id: confirm; objectName: "confirmGraphicAnimation"; text: qsTr("已核对动画参数和关键帧"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) }
            Button { objectName: "applyGraphicAnimation"; text: qsTr("确认保存动画"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.apply() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"; text: dialog.stale ? qsTr("作品已变化，请重新读取；草稿未写入正式内容。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "playGraphicAnimation"; text: qsTr("预览已保存画面"); Accessible.name: text; enabled: Boolean(dialog.report.ready) && !dialog.stale && !dialog.projects.audioIoBusy; onClicked: dialog.playbackRequested(dialog.baseline,dialog.report.firstFrame || 0) }
        Button { objectName: "refreshGraphicAnimation"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
