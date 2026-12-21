import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: panel; objectName: "sequenceEffectReferencePanel"
    required property var projects
    property var selectionBaseline: ({})
    property string clipId: ""
    property string effectId: ""
    property var effects: []
    property double sourceFrame: 0
    property bool active: false
    property bool changingSelection: false
    readonly property var reference: sequenceEffectReferenceController
    readonly property string request: JSON.stringify([active, selectionBaseline, clipId, effectId, effects, Number.isFinite(sourceFrame) ? sourceFrame : null])
    readonly property string imageSource: active ? reference.imageSource : ""
    function syncSelection() {
        if (changingSelection) return
        if (accepted) accepted.checked = false
        if (!active || !clipId || !effectId) { reference.clear(); return }
        reference.select(selectionBaseline, clipId, effectId, effects, sourceFrame)
    }
    onRequestChanged: syncSelection()
    onChangingSelectionChanged: if (!changingSelection) syncSelection()
    Component.onDestruction: if (reference) reference.clear()
    Connections { target: panel.reference
        function onChanged() { if (panel.reference.status !== "confirmation_required") accepted.checked = false }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("素材参照：按当前原素材帧读取，只应用此效果之前的调整。可在画面上修整轮廓或选择取色区域；更换帧或前置效果后，请重新读取。") }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { objectName: "loadSequenceEffectReference"; text: qsTr("读取当前帧参照"); Accessible.name: text
            enabled: panel.active && panel.reference.selected && !panel.projects.audioIoBusy && !panel.reference.busy
            onClicked: panel.reference.start() }
        Button { objectName: "cancelSequenceEffectReference"; text: qsTr("取消读取"); Accessible.name: text
            enabled: panel.reference.busy; onClicked: panel.reference.cancel() }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: panel.reference.message }
    Repeater { model: panel.reference.compatibility.sources || []
        Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: (modelData.sourceName || "") + "：" + (modelData.description || "") }
    }
    CheckBox { id: accepted; objectName: "acceptEffectReferenceLimit"; Layout.fillWidth: true
        visible: panel.reference.status === "confirmation_required"; text: qsTr("已查看上述限制，同意按这些条件读取本次参照")
        Accessible.name: text; contentItem: Label { text: parent.text; wrapMode: Text.Wrap; leftPadding: 40 } }
    Button { objectName: "confirmEffectReferenceLimit"; text: qsTr("确认限制并重新核验"); Accessible.name: text
        visible: panel.reference.status === "confirmation_required"; enabled: accepted.checked && !panel.projects.audioIoBusy
        onClicked: panel.reference.confirmLimited(panel.reference.compatibility.digest || "", accepted.checked) }
}
