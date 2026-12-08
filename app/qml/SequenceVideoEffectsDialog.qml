import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceVideoEffectsDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var impact: ({})
    property var effects: []
    property bool stale: false
    property bool changingEffects: false
    property string localError: ""
    readonly property var selectedClip: (report.clips || [])[clip.currentIndex] || ({})
    readonly property var selectedEffect: effects[effectList.currentIndex] || ({})
    readonly property bool motionEffect: selectedEffect.kind === "stabilize" || selectedEffect.kind === "trackedMask"
    readonly property var modeValues: selectedEffect.kind === "transform" ? ["contain", "cover", "stretch"]
        : selectedEffect.kind === "composite" ? ["normal", "multiply", "screen"]
        : selectedEffect.kind === "grain" ? ["mono", "color"]
        : selectedEffect.kind === "style" ? ["monochrome", "sepia", "posterize"]
        : selectedEffect.kind === "stabilize" ? ["smooth", "lock"] : []
    readonly property var modeLabels: selectedEffect.kind === "transform" ? [qsTr("保留完整画面"), qsTr("填满画幅（裁去边缘）"), qsTr("拉伸至画幅（改变比例）")]
        : selectedEffect.kind === "composite" ? [qsTr("正常混合"), qsTr("正片叠底"), qsTr("滤色")]
        : selectedEffect.kind === "grain" ? [qsTr("单色颗粒"), qsTr("彩色颗粒")]
        : selectedEffect.kind === "style" ? [qsTr("黑白"), qsTr("棕褐"), qsTr("色阶化")]
        : selectedEffect.kind === "stabilize" ? [qsTr("平滑相机路径"), qsTr("锁定分析起帧")] : []
    readonly property bool editable: Boolean(report.ready) && !stale && (!projects.audioIoBusy || sequenceEffectReferenceController.busy || sequenceMotionController.busy) && !selectedClip.locked
    signal saved()
    signal playbackRequested(var baseline)
    title: qsTr("画面效果与关键帧"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(940, parent.width - 32); height: Math.min(940, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); if (confirm) confirm.checked = false; localError = "" }
    function chooseClip() { effects = JSON.parse(JSON.stringify(selectedClip.effects || [])); effectList.currentIndex = effects.length ? 0 : -1; invalidate() }
    function showEditor(value) {
        baseline = value; report = projects.editSequenceVideoEffects(value); stale = !report.ready
        clip.currentIndex = (report.clips || []).length ? 0 : -1; chooseClip(); localError = report.error || ""; open()
    }
    function refresh() {
        var selected = selectedClip.id, effectId = selectedEffect.id
        showEditor(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || ""))
        var index = (report.clips || []).findIndex(function(item) { return item.id === selected })
        if (index >= 0) clip.currentIndex = index
        chooseClip()
        // 保存和重新读取后按身份恢复选择，排序变化不应让下一次操作落到其他效果。
        var effectIndex = effects.findIndex(function(item) { return item.id === effectId })
        if (effectIndex >= 0) effectList.currentIndex = effectIndex
    }
    function setEffects(next, index) {
        // 列表更换模型会短暂重置选中项；把这段刷新视为一次操作，避免丢失仍有效的素材参照。
        changingEffects = true; effects = next; effectList.currentIndex = index; changingEffects = false; invalidate()
    }
    function setField(name, value) {
        var index = effectList.currentIndex; if (index < 0) return
        var next = JSON.parse(JSON.stringify(effects)); next[index][name] = value; setEffects(next, index)
    }
    function setCurve(key, value) { var parameters = JSON.parse(JSON.stringify(selectedEffect.parameters || {})); parameters[key] = value; setField("parameters", parameters) }
    function addEffect() {
        var result = projects.newEditSequenceVideoEffect(baseline, selectedClip.id || "", ["transform", "crop", "composite", "colorGrade", "mask", "chromaKey", "blur", "sharpen", "grain", "style", "stabilize", "trackedMask"][kind.currentIndex])
        if (!result.ready) { localError = result.error; return } setEffects(effects.concat([result.effect]), effects.length)
    }
    function reorder(offset) { var index = effectList.currentIndex, next = effects.slice(), item = next.splice(index, 1)[0]; next.splice(index + offset, 0, item); setEffects(next, index + offset) }
    function values() { return {clipId:selectedClip.id || "", effects:effects} }
    function preview() { confirm.checked = false; impact = projects.previewEditSequenceVideoEffects(baseline, values()); localError = impact.error || "" }
    function applyEffects() {
        if (!editable || projects.audioIoBusy || !impact.canApply || !confirm.checked) return
        if (!projects.applyEditSequenceVideoEffects(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
        refresh(); localError = qsTr("已保存。可预览实际中间帧、关闭效果或从历史撤销。"); saved()
    }
    Connections { target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; dialog.invalidate() } }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() { if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close() }
    }
    Connections { target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) } }
    contentItem: ScrollView {
        clip: true; contentWidth: availableWidth
        ColumnLayout { width: parent.width; spacing: 10
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("原素材保持不变。效果依次处理，可单独关闭或调整顺序；先预览差异并确认保存，再播放实际结果。") }
            ComboBox { id: clip; objectName: "sequenceEffectsClip"; Layout.fillWidth: true; model: dialog.report.clips || []; textRole: "label"
                enabled: !dialog.stale && !dialog.projects.audioIoBusy; Accessible.name: qsTr("画面效果目标片段"); onCurrentIndexChanged: dialog.chooseClip() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: dialog.selectedClip.id ? qsTr("原素材 %1/%2 fps，共 %3 帧，原裁点 [%4, %5)。以下作用范围和关键帧均使用原素材帧号。%6")
                    .arg(dialog.selectedClip.sourceRateNumerator).arg(dialog.selectedClip.sourceRateDenominator).arg(dialog.selectedClip.sourceFrames)
                    .arg(dialog.selectedClip.sourceIn).arg(dialog.selectedClip.sourceOut).arg(dialog.selectedClip.locked ? qsTr("已锁定，请先解除保护。") : "") : qsTr("尚无可编辑的画面片段。") }
            ComboBox { id: kind; objectName: "sequenceEffectsKind"; Layout.fillWidth: true; model: [qsTr("位置、缩放、旋转和翻转"), qsTr("裁切"), qsTr("透明度与混合"), qsTr("基础调色"), qsTr("遮罩与蒙版"), qsTr("色键与背景替换"), qsTr("柔化模糊"), qsTr("细节锐化"), qsTr("画面颗粒"), qsTr("画面风格"), qsTr("画面稳定"), qsTr("运动跟踪遮罩")]; Accessible.name: qsTr("新增效果类型") }
            Button { objectName: "addSequenceVideoEffect"; text: qsTr("添加效果"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.selectedClip.id) && dialog.effects.length < 32; onClicked: dialog.addEffect() }
            ComboBox { id: effectList; objectName: "sequenceEffectsList"; Layout.fillWidth: true; model: dialog.effects; textRole: "name"; Accessible.name: qsTr("按处理顺序排列的效果") }
            Flow { Layout.fillWidth: true; spacing: 8
                Button { objectName: "moveSequenceEffectUp"; text: qsTr("向前处理"); Accessible.name: text; enabled: dialog.editable && effectList.currentIndex > 0; onClicked: dialog.reorder(-1) }
                Button { objectName: "moveSequenceEffectDown"; text: qsTr("向后处理"); Accessible.name: text; enabled: dialog.editable && effectList.currentIndex >= 0 && effectList.currentIndex + 1 < dialog.effects.length; onClicked: dialog.reorder(1) }
                Button { objectName: "removeSequenceVideoEffect"; text: qsTr("移除此效果"); Accessible.name: text; enabled: dialog.editable && effectList.currentIndex >= 0
                    onClicked: { var index = effectList.currentIndex, next = dialog.effects.slice(); next.splice(index, 1); dialog.setEffects(next, Math.min(index, next.length - 1)) } }
            }
            ColumnLayout { Layout.fillWidth: true; visible: Boolean(dialog.selectedEffect.id); enabled: dialog.editable
                TextField { objectName: "sequenceEffectName"; Layout.fillWidth: true; text: dialog.selectedEffect.name || ""; Accessible.name: qsTr("效果名称"); onTextEdited: dialog.setField("name", text) }
                CheckBox { objectName: "sequenceEffectEnabled"; text: qsTr("启用此效果"); Accessible.name: text; checked: Boolean(dialog.selectedEffect.enabled); onClicked: dialog.setField("enabled", checked) }
                Label { text: qsTr("作用范围：原素材起帧（含）／终帧（不含）") }
                TextField { objectName: "sequenceEffectFirstFrame"; Layout.fillWidth: true; text: String(dialog.selectedEffect.firstFrame || 0); Accessible.name: qsTr("效果原素材起帧")
                    onTextEdited: dialog.invalidate(); onEditingFinished: dialog.setField("firstFrame", text.trim().length ? Number(text) : NaN) }
                TextField { objectName: "sequenceEffectEndFrame"; Layout.fillWidth: true; text: String(dialog.selectedEffect.endFrame || 0); Accessible.name: qsTr("效果原素材终帧，不含")
                    onTextEdited: dialog.invalidate(); onEditingFinished: dialog.setField("endFrame", text.trim().length ? Number(text) : NaN) }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: dialog.selectedEffect.kind === "colorGrade"
                    text: qsTr("调色作用于已转换的 SDR 显示画面；HDR 高光在显示转换中可能压缩或裁去，调色不会恢复丢失的高光。冷暖／色调为相对偏移。RGB 曲线的黑白端点固定，中间三个节点可调整。保存后可在预览中打开直方图和波形。") }
                ComboBox { objectName: "sequenceEffectMode"; Layout.fillWidth: true; visible: dialog.modeValues.length > 0
                    model: dialog.modeLabels; currentIndex: dialog.modeValues.indexOf(dialog.selectedEffect.mode)
                    Accessible.name: qsTr("效果适配、混合或风格模式"); onActivated: dialog.setField("mode", dialog.modeValues[currentIndex]) }
                SequenceEffectCurveEditor { Layout.fillWidth: true; parameters: dialog.selectedEffect.parameters || ({}); definitions: (dialog.report.specs || {})[dialog.selectedEffect.kind || ""] || []
                    onCurveEdited: function(key, value) { dialog.setCurve(key, value) }
                    onEditing: dialog.invalidate() }
                SequenceEffectReferencePanel { id: reference; Layout.fillWidth: true; visible: dialog.selectedEffect.kind === "mask" || dialog.selectedEffect.kind === "chromaKey" || dialog.motionEffect
                    projects: dialog.projects; selectionBaseline: dialog.baseline; clipId: dialog.selectedClip.id || ""
                    effectId: dialog.selectedEffect.id || ""; effects: dialog.effects; sourceFrame: dialog.motionEffect ? motion.referenceFrame : dialog.selectedEffect.kind === "mask" ? maskEditor.frame : chromaEditor.frame
                    changingSelection: dialog.changingEffects
                    active: dialog.visible && !dialog.stale && visible }
                SequenceMotionPanel { id: motion; Layout.fillWidth: true; visible: dialog.motionEffect
                    projects: dialog.projects; selectionBaseline: dialog.baseline; clipId: dialog.selectedClip.id || ""
                    effect: dialog.selectedEffect; effects: dialog.effects; changingSelection: dialog.changingEffects
                    active: dialog.visible && !dialog.stale && visible; imageSource: reference.imageSource
                    aspect: (dialog.baseline.sequence || {}).width / ((dialog.baseline.sequence || {}).height || 1)
                    onEffectsAdopted: function(value) { dialog.setEffects(value, effectList.currentIndex) } }
                SequenceMaskEditor { id: maskEditor; Layout.fillWidth: true; visible: dialog.selectedEffect.kind === "mask" || (dialog.selectedEffect.kind === "trackedMask" && motion.editingSeed)
                    mask: dialog.selectedEffect.mask || ({}); effectId: dialog.selectedEffect.id || ""
                    changingSelection: dialog.changingEffects
                    referenceImage: reference.imageSource
                    referenceNote: dialog.selectedEffect.kind === "trackedMask" ? qsTr("轮廓坐标始终相对运动分析起帧，素材参照也固定为起帧。下方帧号只指定形状关键帧的位置；轮廓经轨迹移动后的结果请保存后预览。每帧位置／尺寸修偏可在上方参数中设置。") : ""
                    firstFrame: dialog.selectedEffect.firstFrame || 0; endFrame: dialog.selectedEffect.endFrame || 1
                    aspect: (dialog.baseline.sequence || {}).width / ((dialog.baseline.sequence || {}).height || 1)
                    onMaskEdited: function(value) { dialog.setField("mask", value) }
                    onEditing: dialog.invalidate() }
                SequenceChromaKeyEditor { id: chromaEditor; Layout.fillWidth: true; visible: dialog.selectedEffect.kind === "chromaKey"
                    parameters: dialog.selectedEffect.parameters || ({}); effectId: dialog.selectedEffect.id || ""
                    changingSelection: dialog.changingEffects
                    firstFrame: dialog.selectedEffect.firstFrame || 0; endFrame: dialog.selectedEffect.endFrame || 1
                    aspect: (dialog.baseline.sequence || {}).width / ((dialog.baseline.sequence || {}).height || 1)
                    referenceImage: reference.imageSource
                    onParametersEdited: function(value) { dialog.setField("parameters", value) }
                    onEditing: dialog.invalidate() }
            }
            Button { objectName: "previewSequenceVideoEffects"; text: qsTr("预览效果修改差异"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.selectedClip.id); onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: Boolean(dialog.impact.ready); text: (dialog.impact.notices || []).join("\n"); textFormat: Text.PlainText }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: Boolean(dialog.impact.motionWarning); color: "#E6BD74"; textFormat: Text.PlainText
                text: (dialog.impact.motionWarning || "") + qsTr(" 保存可以保留待修复内容；完成修复或关闭该效果前，无法预览或输出画面。") }
            ListView { id: differences; Layout.fillWidth: true; Layout.preferredHeight: 150; visible: Boolean(dialog.impact.ready); model: dialog.impact.changes || []; clip: true
                activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("效果逐项差异"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { id: difference; required property var modelData; required property int index; width: differences.width; highlighted: ListView.isCurrentItem
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；之后：") + modelData.after
                    background: Rectangle { color: difference.highlighted ? "#4B4233" : "#27292D"; border.color: difference.activeFocus ? "#C49A57" : "transparent" }
                    contentItem: Label { text: difference.Accessible.name; color: "#ECEDEF"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                    onClicked: differences.currentIndex = index }
            }
            CheckBox { id: confirm; objectName: "confirmSequenceVideoEffects"; text: qsTr("已核对效果顺序、原素材范围及关键帧"); Accessible.name: text
                Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.impact.canApply)
                contentItem: Label { text: parent.text; wrapMode: Text.Wrap; leftPadding: 40 } }
            Button { objectName: "applySequenceVideoEffects"; text: qsTr("确认保存效果"); Accessible.name: text; enabled: dialog.editable && !dialog.projects.audioIoBusy && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.applyEffects() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"; text: dialog.stale ? qsTr("作品已变化，请重新读取；旧效果窗口不能覆盖新修订。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "previewSavedSequenceEffects"; text: qsTr("预览已保存画面"); Accessible.name: text; enabled: !dialog.stale && Boolean(dialog.selectedClip.id) && !dialog.projects.audioIoBusy
            onClicked: dialog.playbackRequested(dialog.baseline) }
        Button { objectName: "refreshSequenceVideoEffects"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
