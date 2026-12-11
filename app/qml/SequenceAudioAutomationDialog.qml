import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceAudioAutomationDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var envelope: null
    property var effects: []
    property var impact: ({})
    property bool stale: false
    property string localError: ""
    readonly property var target: (report.targets || [])[targetChoice.currentIndex] || ({})
    readonly property string parameter: parameterChoice.currentIndex === 1 ? "balance" : "gainDb"
    readonly property var curve: envelope ? envelope[parameter] : ({value:0, keys:[]})
    readonly property bool editable: Boolean(report.ready) && Boolean(target.id) && !target.locked && !stale && !projects.audioIoBusy
    signal saved()
    signal playbackRequested(var baseline)
    title: qsTr("声音自动化"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(800, parent.width - 32); height: Math.min(880, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); confirm.checked = false; localError = "" }
    function loadParameter() { numericValue.text = String(curve.value); keys.currentIndex = -1; interpolation.currentIndex = 0 }
    function loadTarget() {
        envelope = target.envelope ? JSON.parse(JSON.stringify(target.envelope)) : null
        effects = target.kind === "track" ? JSON.parse(JSON.stringify(target.effects || [])) : []
        loadParameter(); sample.text = "0"; invalidate()
    }
    function showEditor(value, targetId) {
        baseline = value; report = projects.editSequenceAudioAutomation(value); stale = !report.ready
        var index = (report.targets || []).findIndex(function(t) { return t.id === targetId })
        targetChoice.currentIndex = index >= 0 ? index : (report.targets || []).length ? 0 : -1
        loadTarget(); localError = report.error || ""; open()
    }
    function refresh() { showEditor(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || ""), target.id || "") }
    function values() { return {targetId:target.id || "", envelope:envelope, effects:effects} }
    function addEffect(kind) {
        if (!editable || target.kind !== "track") return
        invalidate()
        var defaults = {
            eqLow:{frequency:120,gainDb:0}, eqHigh:{frequency:4000,gainDb:0},
            compressor:{thresholdDb:-18,ratio:3,attackMs:20,releaseMs:150}, denoise:{noiseFloorDb:-35},
            reverb:{inGain:.7,outGain:.8,delayMs:60,decay:.25}, limiter:{limit:.95,attackMs:5,releaseMs:50}
        }
        var next = JSON.parse(JSON.stringify(effects))
        if (next.length >= 16 || next.some(function(e) { return e.kind === kind })) { localError = qsTr("同一声音轨最多添加 16 项处理器，且每种处理器只能添加一次。"); return }
        next.push({id:effectId(),kind:kind,enabled:true,parameters:defaults[kind]})
        effects = next
    }
    function effectId() {
        return "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx".replace(/[xy]/g, function(c) {
            var r = Math.random() * 16 | 0; return (c === "x" ? r : (r & 3 | 8)).toString(16)
        })
    }
    function effectLabel(kind) {
        return ({eqLow:qsTr("低频均衡"),eqHigh:qsTr("高频均衡"),compressor:qsTr("压缩"),denoise:qsTr("频谱降噪"),reverb:qsTr("混响"),limiter:qsTr("限幅")})[kind] || kind
    }
    function effectDescription(effect) {
        var p = effect.parameters
        if (effect.kind === "eqLow" || effect.kind === "eqHigh") return qsTr("中心频率 %1 Hz · 增益 %2 dB").arg(p.frequency).arg(p.gainDb)
        if (effect.kind === "compressor") return qsTr("阈值 %1 dB · 压缩比 %2:1 · 起音 %3 ms · 释放 %4 ms").arg(p.thresholdDb).arg(p.ratio).arg(p.attackMs).arg(p.releaseMs)
        if (effect.kind === "denoise") return qsTr("噪声底 %1 dB · 逐帧频谱抑制；会保留采样数并可能影响低电平对白").arg(p.noiseFloorDb)
        if (effect.kind === "reverb") return qsTr("输入 %1 · 输出 %2 · 延迟 %3 ms · 衰减 %4").arg(p.inGain).arg(p.outGain).arg(p.delayMs).arg(p.decay)
        if (effect.kind === "limiter") return qsTr("前瞻峰值上限 %1 · 起音 %2 ms · 释放 %3 ms").arg(p.limit).arg(p.attackMs).arg(p.releaseMs)
        return ""
    }
    function effectParameterLabel(key) {
        return ({frequency:qsTr("频率 Hz"),gainDb:qsTr("增益 dB"),thresholdDb:qsTr("阈值 dB"),ratio:qsTr("压缩比"),attackMs:qsTr("起音 ms"),releaseMs:qsTr("释放 ms"),noiseFloorDb:qsTr("噪声底 dB"),inGain:qsTr("输入增益"),outGain:qsTr("输出增益"),delayMs:qsTr("延迟 ms"),decay:qsTr("衰减"),limit:qsTr("峰值上限"),knee:qsTr("软膝宽度")})[key] || key
    }
    function setEffectParameter(index, key, text) {
        invalidate(); var value = Number(text)
        if (!isFinite(value)) { localError = qsTr("处理器参数须为有限数值。"); return }
        var next = JSON.parse(JSON.stringify(effects)); next[index].parameters[key] = value; effects = next
    }
    function toggleEffect(index, enabled) {
        invalidate(); var next = JSON.parse(JSON.stringify(effects)); next[index].enabled = enabled; effects = next
    }
    function removeEffect(index) { invalidate(); var next = JSON.parse(JSON.stringify(effects)); next.splice(index,1); effects = next }
    function change(op) {
        invalidate()
        if (!editable || !envelope) return
        var next = JSON.parse(JSON.stringify(envelope)), c = next[parameter]
        var value = numericValue.text.trim() ? Number(numericValue.text) : NaN
        var position = sample.text.trim() ? Number(sample.text) : NaN
        if (op !== "removeKey" && (!isFinite(value) || value < (parameter === "gainDb" ? -96 : -1) || value > (parameter === "gainDb" ? 24 : 1))) {
            localError = qsTr("请输入允许范围内的数值。"); return
        }
        if (op === "setBase") c.value = value
        else if (op === "removeKey") { if (keys.currentIndex < 0) return; c.keys.splice(keys.currentIndex, 1) }
        else {
            if (!isFinite(position) || Math.floor(position) !== position || position < 0 || position > 4147200000) {
                localError = qsTr("关键点位置须为 0 至 4147200000 的整数采样。"); return
            }
            var index = c.keys.findIndex(function(k) { return Number(k.sample) === position })
            var key = {sample:String(position), value:value, interpolation:["linear","hold","smooth"][interpolation.currentIndex]}
            if (index >= 0) c.keys[index] = key
            else if (c.keys.length < 4096) c.keys.push(key)
            else { localError = qsTr("每条曲线最多 4096 个关键点。"); return }
            c.keys.sort(function(a,b) { return Number(a.sample) - Number(b.sample) })
        }
        envelope = next; keys.currentIndex = -1
    }
    function setEnabled(value) { var next = JSON.parse(JSON.stringify(envelope)); next.enabled = value; envelope = next; invalidate() }
    function setFade(kind, enabled, first, end) {
        invalidate()
        var a = first.trim() ? Number(first) : NaN, b = end.trim() ? Number(end) : NaN
        if (enabled && (!isFinite(a) || !isFinite(b) || Math.floor(a) !== a || Math.floor(b) !== b || a < 0 || b <= a || b > 4147200000)) {
            localError = qsTr("淡入淡出须使用整数采样，终点大于起点，范围不超过 24 小时。"); return
        }
        var next = JSON.parse(JSON.stringify(envelope)); next[kind] = enabled ? {firstSample:String(a),endSample:String(b)} : null
        envelope = next
    }
    function preview() { confirm.checked = false; impact = projects.previewSequenceAudioAutomation(baseline, values()); localError = impact.error || "" }
    function apply() {
        if (!editable || !confirm.checked || !impact.canApply) return
        if (!projects.applySequenceAudioAutomation(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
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
            ComboBox { id: targetChoice; objectName: "audioAutomationTarget"; Layout.fillWidth: true; model: dialog.report.targets || []; textRole: "label"
                Accessible.name: qsTr("声音轨或片段"); enabled: !dialog.stale && !dialog.projects.audioIoBusy; onActivated: dialog.loadTarget() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.target.id ? (dialog.target.basis || "") + (dialog.target.locked ? qsTr(" 此内容已锁定。") : "") : qsTr("请先添加声音轨或声音片段。") }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("每秒 48000 个采样。片段曲线跟随原素材，整轨曲线跟随时间线；固定值在没有关键点时生效，关键点范围外保持最近值。") }
            CheckBox { objectName: "audioAutomationEnabled"; text: qsTr("启用自动化"); Accessible.name: text
                checked: Boolean(dialog.envelope && dialog.envelope.enabled); enabled: dialog.editable && Boolean(dialog.envelope); onClicked: dialog.setEnabled(checked) }
            Flow { Layout.fillWidth: true; spacing: 8
                Button { objectName: "clearAudioAutomation"; text: qsTr("清除自动化草稿"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.envelope); onClicked: { dialog.envelope = null; dialog.invalidate() } }
                Button { objectName: "restoreAudioAutomation"; text: qsTr("载入已保存／默认参数"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.loadTarget() }
            }
            ColumnLayout { Layout.fillWidth: true; enabled: dialog.editable && Boolean(dialog.envelope)
                ComboBox { id: parameterChoice; objectName: "audioAutomationParameter"; Layout.fillWidth: true; model: [qsTr("音量（-96 至 +24 dB）"),qsTr("左右平衡（-1 全左，0 居中，+1 全右）")]; Accessible.name: qsTr("声音参数"); onActivated: { dialog.loadParameter(); dialog.invalidate() } }
                Label { text: dialog.parameter === "gainDb" ? qsTr("音量值（dB）") : qsTr("左右平衡值") }
                TextField { id: numericValue; objectName: "audioAutomationValue"; Layout.fillWidth: true; Accessible.name: qsTr("声音参数数值"); placeholderText: Accessible.name; onTextEdited: dialog.invalidate() }
                Label { text: qsTr("关键点位置（采样，每秒 48000）") }
                TextField { id: sample; objectName: "audioAutomationSample"; Layout.fillWidth: true; Accessible.name: qsTr("关键点位置（采样）"); placeholderText: Accessible.name; onTextEdited: dialog.invalidate() }
                ComboBox { id: interpolation; objectName: "audioAutomationInterpolation"; Layout.fillWidth: true; model: [qsTr("线性"),qsTr("保持"),qsTr("平滑")]; Accessible.name: qsTr("到下一关键点的插值"); onActivated: dialog.invalidate() }
                Flow { Layout.fillWidth: true; spacing: 8
                    Button { objectName: "audioAutomationSetBase"; text: qsTr("设置固定值"); Accessible.name: text; onClicked: dialog.change("setBase") }
                    Button { objectName: "audioAutomationSetKey"; text: qsTr("新增／更新关键点"); Accessible.name: text; onClicked: dialog.change("setKey") }
                    Button { objectName: "audioAutomationRemoveKey"; text: qsTr("删除所选关键点"); Accessible.name: text; enabled: keys.currentIndex >= 0; onClicked: dialog.change("removeKey") }
                }
                ListView { id: keys; objectName: "audioAutomationKeys"; Layout.fillWidth: true; Layout.preferredHeight: 110; clip: true
                    // ListView may focus a row before the window focus signal.
                    // Reveal the full key editor after that row is positioned.
                    onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { if (keys.activeFocus) FocusNavigation.reveal(keys) })
                    model: dialog.curve.keys; currentIndex: -1; activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("声音关键点"); ScrollBar.vertical: ScrollBar {}
                    function select(index) { currentIndex = index; var k = dialog.curve.keys[index]; if (k) { numericValue.text = String(k.value); sample.text = k.sample; interpolation.currentIndex = ["linear","hold","smooth"].indexOf(k.interpolation); dialog.invalidate() } }
                    Keys.onReturnPressed: select(currentIndex)
                    delegate: ItemDelegate { required property var modelData; required property int index; width: keys.width; highlighted: ListView.isCurrentItem
                        text: qsTr("%1 采样 · %2 秒 · 值 %3 · %4").arg(modelData.sample).arg((Number(modelData.sample)/48000).toFixed(6)).arg(modelData.value)
                            .arg(modelData.interpolation === "linear" ? qsTr("线性") : modelData.interpolation === "hold" ? qsTr("保持") : qsTr("平滑"))
                        Accessible.name: text; onClicked: keys.select(index) }
                }
                Repeater { model: [{key:"fadeIn",label:qsTr("淡入")},{key:"fadeOut",label:qsTr("淡出")}]
                    delegate: ColumnLayout { id: fadeRow; required property var modelData; Layout.fillWidth: true
                        readonly property var range: dialog.envelope ? dialog.envelope[modelData.key] : null
                        Label { text: fadeRow.modelData.label + (fadeRow.range ? qsTr("：%1 至 %2 采样").arg(fadeRow.range.firstSample).arg(fadeRow.range.endSample) : qsTr("：未设置")); Accessible.name: text }
                        Label { text: qsTr("起点（采样）") }
                        TextField { id: fadeFirst; objectName: fadeRow.modelData.key + "FirstSample"; Layout.fillWidth: true; text: fadeRow.range ? fadeRow.range.firstSample : "0"; Accessible.name: fadeRow.modelData.label + qsTr("起点采样"); placeholderText: Accessible.name; onTextEdited: dialog.invalidate() }
                        Label { text: qsTr("终点（采样，不含）") }
                        TextField { id: fadeEnd; objectName: fadeRow.modelData.key + "EndSample"; Layout.fillWidth: true; text: fadeRow.range ? fadeRow.range.endSample : "48000"; Accessible.name: fadeRow.modelData.label + qsTr("终点采样"); placeholderText: Accessible.name; onTextEdited: dialog.invalidate() }
                        Flow { Layout.fillWidth: true; spacing: 8
                            Button { objectName: fadeRow.modelData.key + "Set"; text: qsTr("设置") + fadeRow.modelData.label; Accessible.name: text; onClicked: dialog.setFade(fadeRow.modelData.key,true,fadeFirst.text,fadeEnd.text) }
                            Button { objectName: fadeRow.modelData.key + "Clear"; text: qsTr("清除") + fadeRow.modelData.label; Accessible.name: text; enabled: Boolean(fadeRow.range); onClicked: dialog.setFade(fadeRow.modelData.key,false,"","") }
                        }
                    }
                }
            }
            GroupBox { Layout.fillWidth: true; title: qsTr("轨道处理器（按列表顺序）"); visible: dialog.target.kind === "track"
                ColumnLayout { anchors.fill: parent; spacing: 6
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("处理器作用于该轨混合后的声音，参数保存在剪辑版本中；关闭单项会保留参数。") }
                    Flow { Layout.fillWidth: true; spacing: 6
                        Repeater { model: [{kind:"eqLow",label:qsTr("低频均衡")},{kind:"eqHigh",label:qsTr("高频均衡")},{kind:"compressor",label:qsTr("压缩")},{kind:"denoise",label:qsTr("噪声门")},{kind:"reverb",label:qsTr("混响")},{kind:"limiter",label:qsTr("限幅")}]
                            delegate: Button { required property var modelData; objectName: "addAudioEffect_" + modelData.kind
                                text: qsTr("添加：") + modelData.label; enabled: dialog.editable && !dialog.effects.some(function(e) { return e.kind === modelData.kind })
                                onClicked: dialog.addEffect(modelData.kind) }
                        }
                    }
                    Repeater { model: dialog.effects
                        delegate: Frame { id: effectFrame; required property var modelData; required property int index; Layout.fillWidth: true
                            ColumnLayout { anchors.fill: parent
                                RowLayout { Layout.fillWidth: true
                                    CheckBox { objectName: "audioEffectEnabled_" + index; checked: modelData.enabled; text: dialog.effectLabel(modelData.kind)
                                        Accessible.name: text; enabled: dialog.editable; onClicked: dialog.toggleEffect(index,checked) }
                                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.effectDescription(modelData) }
                                    Button { objectName: "removeAudioEffect_" + index; text: qsTr("移除"); enabled: dialog.editable; onClicked: dialog.removeEffect(index) }
                                }
                                Flow { Layout.fillWidth: true; spacing: 8
                                    Repeater { model: effectFrame.modelData && effectFrame.modelData.parameters ? Object.keys(effectFrame.modelData.parameters) : []
                                        delegate: RowLayout { required property var modelData
                                            Label { text: dialog.effectParameterLabel(modelData) }
                                            TextField { objectName: "audioEffectParameter_" + effectFrame.index + "_" + modelData; width: 100
                                                text: String(effectFrame.modelData && effectFrame.modelData.parameters ? effectFrame.modelData.parameters[modelData] : "");
                                                Accessible.name: (effectFrame.modelData ? dialog.effectLabel(effectFrame.modelData.kind) + " · " : "") + dialog.effectParameterLabel(modelData)
                                                enabled: dialog.editable && Boolean(effectFrame.modelData); onEditingFinished: if (effectFrame.modelData) dialog.setEffectParameter(effectFrame.index,modelData,text) }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            Button { objectName: "previewAudioAutomation"; text: qsTr("预览声音修改差异"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.preview() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: Boolean(dialog.impact.ready); text: (dialog.impact.notices || []).join("\n") }
            ListView { id: differences; Layout.fillWidth: true; Layout.preferredHeight: 130; visible: Boolean(dialog.impact.ready); model: dialog.impact.changes || []; clip: true
                activeFocusOnTab: true; keyNavigationEnabled: true; Accessible.name: qsTr("声音自动化逐项差异"); ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate { required property var modelData; width: differences.width
                    Accessible.name: modelData.field + qsTr("；原来：") + modelData.before + qsTr("；之后：") + modelData.after
                    contentItem: Label { text: parent.Accessible.name; wrapMode: Text.Wrap; textFormat: Text.PlainText } }
            }
            CheckBox { id: confirm; objectName: "confirmAudioAutomation"; text: qsTr("已核对声音参数和关键点"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) }
            Button { objectName: "applyAudioAutomation"; text: qsTr("确认保存声音自动化"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) && confirm.checked; onClicked: dialog.apply() }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"; text: dialog.stale ? qsTr("作品已变化，请重新读取；草稿未写入正式内容。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "playAudioAutomation"; text: qsTr("试听已保存版本"); Accessible.name: text; enabled: Boolean(dialog.report.ready) && !dialog.stale && !dialog.projects.audioIoBusy; onClicked: dialog.playbackRequested(dialog.baseline) }
        Button { objectName: "refreshAudioAutomation"; text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() }
    }
}
