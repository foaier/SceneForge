import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: editor
    property var parameters: ({})
    property var definitions: []
    readonly property var selected: definitions[parameter.currentIndex] || ({})
    readonly property var curve: parameters[selected.key || ""] || ({value:0, keys:[]})
    property string error: ""
    signal curveEdited(string key, var value)
    signal editing()
    function number(text) { return String(text).trim().length ? Number(text) : NaN }
    function change(value, keys) { error = ""; curveEdited(selected.key || "", {value:value, keys:keys}) }
    function selectKey() {
        var point = (curve.keys || [])[keyList.currentIndex]
        if (!point) return
        keyFrame.text = String(point.frame); keyValue.text = String(point.value)
        interpolation.currentIndex = ["linear", "hold", "smooth"].indexOf(point.interpolation)
    }
    function saveKey() {
        var frame = number(keyFrame.text), value = number(keyValue.text)
        if (!Number.isInteger(frame) || frame < 0 || !Number.isFinite(value)) { error = qsTr("请输入非负整数原素材帧号和有限数值。"); return }
        var keys = (curve.keys || []).filter(function(key) { return key.frame !== frame })
        keys.push({frame:frame, value:value, interpolation:["linear", "hold", "smooth"][interpolation.currentIndex]})
        keys.sort(function(a, b) { return a.frame - b.frame }); change(curve.value, keys)
        keyList.currentIndex = keys.findIndex(function(key) { return key.frame === frame })
    }
    Label { text: qsTr("参数与关键帧") }
    ComboBox { id: parameter; objectName: "sequenceEffectParameter"; Layout.fillWidth: true; model: editor.definitions; textRole: "label"
        Accessible.name: qsTr("效果参数"); onCurrentIndexChanged: { editor.error = ""; keyList.currentIndex = -1 } }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap
        text: editor.selected.key ? qsTr("范围 %1 至 %2。固定值仅在没有关键帧时使用。").arg(editor.selected.minimum).arg(editor.selected.maximum) : qsTr("请选择效果参数。") }
    TextField { objectName: "sequenceEffectConstant"; Layout.fillWidth: true; text: String(editor.curve.value)
        Accessible.name: qsTr("参数固定值"); onTextEdited: editor.editing(); onEditingFinished: editor.change(editor.number(text), editor.curve.keys || []) }
    ListView { id: keyList; objectName: "sequenceEffectKeys"; Layout.fillWidth: true; Layout.preferredHeight: 125; clip: true
        model: editor.curve.keys || []; currentIndex: -1; activeFocusOnTab: true; keyNavigationEnabled: true
        Accessible.name: qsTr("原素材关键帧列表"); ScrollBar.vertical: ScrollBar {}
        onCurrentIndexChanged: editor.selectKey()
        delegate: ItemDelegate { id: point; required property var modelData; required property int index; width: keyList.width
            highlighted: ListView.isCurrentItem; Accessible.name: qsTr("原素材第 %1 帧，值 %2，%3").arg(modelData.frame).arg(modelData.value)
                .arg(modelData.interpolation === "hold" ? qsTr("保持") : modelData.interpolation === "smooth" ? qsTr("平滑") : qsTr("线性"))
            background: Rectangle { color: point.highlighted ? Theme.selected : Theme.panel; border.color: point.activeFocus ? Theme.accent : "transparent" }
            contentItem: Label { text: point.Accessible.name; color: Theme.text; wrapMode: Text.Wrap; textFormat: Text.PlainText }
            onClicked: keyList.currentIndex = index
        }
    }
    TextField { id: keyFrame; objectName: "sequenceEffectKeyFrame"; Layout.fillWidth: true; placeholderText: qsTr("原素材帧号，从 0 开始")
        Accessible.name: qsTr("关键帧原素材帧号") }
    TextField { id: keyValue; objectName: "sequenceEffectKeyValue"; Layout.fillWidth: true; placeholderText: qsTr("该帧的参数值")
        Accessible.name: qsTr("关键帧参数值") }
    ComboBox { id: interpolation; objectName: "sequenceEffectInterpolation"; Layout.fillWidth: true
        model: [qsTr("线性变化"), qsTr("保持到下一关键帧"), qsTr("平滑起止")]; Accessible.name: qsTr("到下一关键帧的插值方式") }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { objectName: "saveSequenceEffectKey"; text: qsTr("添加／更新该帧"); Accessible.name: text; onClicked: editor.saveKey() }
        Button { objectName: "removeSequenceEffectKey"; text: qsTr("删除选中关键帧"); Accessible.name: text; enabled: keyList.currentIndex >= 0
            onClicked: { var next = (editor.curve.keys || []).slice(); next.splice(keyList.currentIndex, 1); editor.change(editor.curve.value, next); keyList.currentIndex = -1 } }
        Button { objectName: "clearSequenceEffectKeys"; text: qsTr("恢复固定值"); Accessible.name: text; enabled: (editor.curve.keys || []).length > 0
            onClicked: editor.change(editor.curve.value, []) }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: editor.error; textFormat: Text.PlainText; color: Theme.warning }
}
