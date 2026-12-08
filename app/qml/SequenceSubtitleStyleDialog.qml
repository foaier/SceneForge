import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceSubtitleStyleDialog"
    required property var projects
    property var baseline: ({})
    property string bindingId: ""
    property var report: ({})
    property var style: null
    property var impact: ({})
    property string localError: ""
    property bool stale: false
    readonly property bool editable: Boolean(report.ready) && !report.locked && !stale && !projects.audioIoBusy
    readonly property string parameter: ((report.specs || [])[parameterChoice.currentIndex] || {}).key || ""
    readonly property var curve: style && style.animation && parameter ? style.animation.parameters[parameter] : ({value:0, keys:[]})
    signal saved()
    signal playbackRequested(var baseline, int frame)
    title: qsTr("字幕位置、样式与动画"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(820, parent.width - 32); height: Math.min(900, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() { impact = ({}); confirm.checked = false; localError = "" }
    function showEditor(value, id) {
        baseline = value; bindingId = id; report = projects.editSequenceSubtitleStyle(value, id); stale = !report.ready
        style = report.ready ? JSON.parse(JSON.stringify(report.style)) : null
        loadFields(); parameterChoice.currentIndex = 0; frame.text = "0"; loadParameter(); invalidate(); localError = report.error || ""; open()
    }
    function loadFields() {
        for (var i = 0; i < fields.count; ++i) {
            var field = fields.itemAt(i)
            field.text = style ? String(style[field.fieldKey]) : ""
        }
        var family = style ? style.fontFamily : ""
        fontChoice.currentIndex = fontChoice.model.indexOf(family)
        fontChoice.editText = family
        alignment.currentIndex = style ? ["left", "center", "right"].indexOf(style.alignment) : 1
    }
    function values() {
        if (!style) return {bindingId:bindingId, style:null}
        var next = JSON.parse(JSON.stringify(style))
        for (var i = 0; i < fields.count; ++i) {
            var field = fields.itemAt(i)
            next[field.fieldKey] = field.numeric ? (field.text.trim().length ? Number(field.text) : NaN) : field.text.toUpperCase()
        }
        next.fontFamily = fontChoice.editText; next.alignment = ["left", "center", "right"][alignment.currentIndex]
        return {bindingId:bindingId, style:next}
    }
    function setField(key, value) { var next = values().style; if (!next) return; next[key] = value; style = next; invalidate() }
    function loadParameter() { numericValue.text = String(curve.value); keys.currentIndex = -1; interpolation.currentIndex = 0 }
    function change(operation) {
        var result = projects.changeSequenceSubtitleAnimation(baseline, values(), {operation:operation, parameter:parameter,
            frame:frame.text, index:String(keys.currentIndex), value:numericValue.text.trim().length ? Number(numericValue.text) : NaN,
            interpolation:["linear", "hold", "smooth"][interpolation.currentIndex]})
        if (!result.ready) { invalidate(); localError = result.error; return }
        var selected = keys.currentIndex; style = result.style; keys.currentIndex = operation === "removeKey" ? -1 : selected; invalidate()
    }
    function preview() { confirm.checked = false; impact = projects.previewSequenceSubtitleStyle(baseline, values()); localError = impact.error || "" }
    function refresh() { showEditor(projects.editSequenceSnapshot((baseline.sequence || {}).versionId || ""), bindingId) }
    function apply() {
        if (!editable || !confirm.checked || !impact.canApply) return
        if (!projects.applySequenceSubtitleStyle(baseline, values(), impact.confirmation || "")) { localError = projects.errorMessage; return }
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
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("样式应用于该关联中的每句字幕。位置和字号使用画幅比例；空字体表示系统默认字体。长句可能超出文字框，请保存后播放检查。") }
            RowLayout {
                CheckBox { text: qsTr("启用自定义样式"); Accessible.name: text; checked: Boolean(dialog.style && dialog.style.enabled)
                    enabled: dialog.editable && dialog.style !== null; onToggled: dialog.setField("enabled", checked) }
                CheckBox { text: qsTr("粗体"); Accessible.name: text; checked: Boolean(dialog.style && dialog.style.bold)
                    enabled: dialog.editable && dialog.style !== null; onToggled: dialog.setField("bold", checked) }
                Button { text: dialog.style ? qsTr("移除自定义样式") : qsTr("建立自定义样式"); Accessible.name: text; enabled: dialog.editable
                    onClicked: { dialog.style = dialog.style ? null : JSON.parse(JSON.stringify(dialog.report.defaultStyle)); dialog.loadFields(); dialog.invalidate() } }
            }
            GridLayout { Layout.fillWidth: true; columns: width < 560 ? 1 : 2
                Repeater { id: fields
                    model: [ {key:"x",label:qsTr("水平位置"),numeric:true}, {key:"y",label:qsTr("垂直位置"),numeric:true},
                        {key:"width",label:qsTr("文字框宽度"),numeric:true}, {key:"height",label:qsTr("文字框高度"),numeric:true},
                        {key:"fontSize",label:qsTr("字号占画面高度"),numeric:true}, {key:"color",label:qsTr("文字颜色 #AARRGGBB"),numeric:false},
                        {key:"background",label:qsTr("背景颜色 #AARRGGBB"),numeric:false} ]
                    ColumnLayout { required property var modelData; readonly property string fieldKey: modelData.key; readonly property bool numeric: modelData.numeric
                        property alias text: entry.text
                        Layout.fillWidth: true
                        Label { Layout.fillWidth: true; text: parent.modelData.label; wrapMode: Text.Wrap }
                        TextField { id: entry; objectName: "subtitleStyle_" + parent.fieldKey; Layout.fillWidth: true; Accessible.name: parent.modelData.label
                            enabled: dialog.editable && dialog.style !== null; onTextEdited: dialog.invalidate() }
                    }
                }
            }
            Label { text: qsTr("字幕字体（留空使用系统默认）"); Layout.fillWidth: true; wrapMode: Text.Wrap }
            ComboBox { id: fontChoice; objectName: "subtitleStyleFont"; Layout.fillWidth: true; editable: true
                model: { var choices = [""]; for (var family of (dialog.report.fonts || [])) choices.push(family); return choices }
                Accessible.name: qsTr("字幕字体，留空使用系统默认"); enabled: dialog.editable && dialog.style !== null; onEditTextChanged: dialog.invalidate() }
            ComboBox { id: alignment; objectName: "subtitleStyleAlignment"; Layout.fillWidth: true; model: [qsTr("左对齐"),qsTr("居中"),qsTr("右对齐")]
                Accessible.name: qsTr("字幕对齐"); enabled: dialog.editable && dialog.style !== null; onActivated: dialog.invalidate() }
            RowLayout {
                Button { objectName: "subtitleCreateAnimation"; text: dialog.style && dialog.style.animation ? qsTr("移除动画") : qsTr("建立动画"); Accessible.name: text
                    enabled: dialog.editable && dialog.style !== null; onClicked: { dialog.setField("animation", dialog.style.animation ? null : JSON.parse(JSON.stringify(dialog.report.defaultAnimation))); dialog.loadParameter() } }
                CheckBox { text: qsTr("启用动画"); Accessible.name: text; checked: Boolean(dialog.style && dialog.style.animation && dialog.style.animation.enabled)
                    enabled: dialog.editable && Boolean(dialog.style && dialog.style.animation); onToggled: {
                        var next = JSON.parse(JSON.stringify(dialog.style.animation)); next.enabled = checked; dialog.setField("animation", next)
                    } }
            }
            ColumnLayout { Layout.fillWidth: true; visible: Boolean(dialog.style && dialog.style.animation)
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("关键帧相对每句原字幕的起点。裁剪保留动画进度；较短字幕结束时动画也结束。关键帧之外保持最近值。") }
                ComboBox { id: parameterChoice; objectName: "subtitleAnimationParameter"; Layout.fillWidth: true; model: dialog.report.specs || []; textRole: "label"
                    Accessible.name: qsTr("字幕动画参数"); enabled: dialog.editable; onActivated: dialog.loadParameter() }
                TextField { id: frame; objectName: "subtitleAnimationFrame"; Layout.fillWidth: true; placeholderText: qsTr("相对每句原字幕的帧号")
                    Accessible.name: placeholderText; enabled: dialog.editable; onTextEdited: dialog.invalidate() }
                TextField { id: numericValue; objectName: "subtitleAnimationValue"; Layout.fillWidth: true; placeholderText: qsTr("动画参数值")
                    Accessible.name: placeholderText; enabled: dialog.editable; onTextEdited: dialog.invalidate() }
                ComboBox { id: interpolation; objectName: "subtitleAnimationInterpolation"; Layout.fillWidth: true; model: [qsTr("线性"),qsTr("保持"),qsTr("平滑")]
                    Accessible.name: qsTr("字幕动画插值"); enabled: dialog.editable; onActivated: dialog.invalidate() }
                Flow { Layout.fillWidth: true; spacing: 6
                    Button { objectName: "subtitleAnimationBase"; text: qsTr("设置固定值"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.change("setBase") }
                    Button { objectName: "subtitleAnimationSetKey"; text: qsTr("设置关键帧"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.change("setKey") }
                    Button { objectName: "subtitleAnimationUpdateKey"; text: qsTr("修改所选关键帧"); Accessible.name: text; enabled: dialog.editable && keys.currentIndex >= 0; onClicked: dialog.change("updateKey") }
                    Button { objectName: "subtitleAnimationRemoveKey"; text: qsTr("删除所选关键帧"); Accessible.name: text; enabled: dialog.editable && keys.currentIndex >= 0; onClicked: dialog.change("removeKey") }
                }
                ComboBox { id: keys; objectName: "subtitleAnimationKeys"; Layout.fillWidth: true; Accessible.name: qsTr("字幕动画关键帧列表")
                    model: (dialog.curve.keys || []).map(function(k) { return k.time.numerator + "/" + k.time.denominator + qsTr(" 秒 · ") + k.value + " · " + k.interpolation })
                    enabled: dialog.editable; onActivated: { var key = dialog.curve.keys[currentIndex]; if (key) { numericValue.text = String(key.value); interpolation.currentIndex = ["linear","hold","smooth"].indexOf(key.interpolation) } } }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#E6BD74"
                text: dialog.stale ? qsTr("内容已变化，请重新读取后编辑。") : dialog.report.locked ? qsTr("该字幕关联已锁定。") : dialog.localError || dialog.impact.notice || "" }
            Repeater { model: dialog.impact.changes || []
                Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: (modelData.field || "") + "：" + (modelData.before || "") + " → " + (modelData.after || "") } }
            CheckBox { id: confirm; objectName: "confirmSubtitleStyle"; text: qsTr("已核对字幕样式修改范围"); Accessible.name: text; enabled: dialog.editable && Boolean(dialog.impact.canApply) }
            Flow { Layout.fillWidth: true; spacing: 6
                Button { objectName: "previewSubtitleStyle"; text: qsTr("预览修改差异"); Accessible.name: text; enabled: dialog.editable; onClicked: dialog.preview() }
                Button { objectName: "applySubtitleStyle"; text: qsTr("确认保存样式"); Accessible.name: text; enabled: dialog.editable && confirm.checked && Boolean(dialog.impact.canApply); onClicked: dialog.apply() }
                Button { objectName: "playSubtitleStyle"; text: qsTr("播放已保存字幕"); Accessible.name: text; enabled: !dialog.stale && !dialog.projects.audioIoBusy && Boolean(dialog.report.ready)
                    onClicked: { var value = dialog.baseline; var start = dialog.report.firstFrame || 0; dialog.close(); dialog.playbackRequested(value, start) } }
                Button { text: qsTr("重新读取"); Accessible.name: text; enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
            }
        }
    }
    footer: DialogButtonBox { Button { text: qsTr("关闭"); Accessible.name: text; onClicked: dialog.close() } }
}
