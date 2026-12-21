import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "Forge"

ColumnLayout {
    id: editor; objectName: "sequenceChromaKeyEditor"
    property var parameters: ({})
    property string effectId: ""
    property bool changingSelection: false
    property string frameOwner: ""
    property double firstFrame: 0
    property double endFrame: 1
    property real aspect: 16 / 9
    property string referenceImage: ""
    property var sampled: ({})
    property string error: ""
    readonly property real frame: number(frameField.text)
    readonly property var region: ({x:number(regionX.text), y:number(regionY.text), width:number(regionWidth.text), height:number(regionHeight.text)})
    readonly property bool validRegion: Number.isFinite(region.x) && Number.isFinite(region.y) && Number.isFinite(region.width) && Number.isFinite(region.height)
        && region.x >= 0 && region.y >= 0 && region.width > 0 && region.height > 0 && region.x + region.width <= 1 && region.y + region.height <= 1
    readonly property bool validFrame: Number.isInteger(frame) && frame >= firstFrame && frame < endFrame
    signal parametersEdited(var value)
    signal editing()
    function number(text) { return text.trim().length ? Number(text) : NaN }
    function sampleRegion() {
        sampled = sequenceEffectReferenceController.sampleColor(sequenceEffectReferenceController.requestKey, region.x, region.y, region.width, region.height)
        if (!sampled.ready) { error = sampled.error || ""; return }
        var next = JSON.parse(JSON.stringify(parameters)), names = ["keyRed", "keyGreen", "keyBlue"], colors = [sampled.red, sampled.green, sampled.blue]
        var animated = names.some(function(name) { return (next[name].keys || []).length > 0 })
        for (var i = 0; i < names.length; ++i) {
            var curve = next[names[i]]
            if (animated) {
                var existing = curve.keys.find(function(key) { return key.frame === editor.frame })
                curve.keys = curve.keys.filter(function(key) { return key.frame !== editor.frame })
                curve.keys.push({frame:frame, value:colors[i], interpolation:existing ? existing.interpolation : "linear"})
                curve.keys.sort(function(a, b) { return a.frame - b.frame })
            } else curve.value = colors[i]
        }
        error = ""; parametersEdited(next)
    }
    function selectRegion(x1, y1, x2, y2) {
        var left = Math.min(x1, x2), top = Math.min(y1, y2)
        var width = Math.max(1 / Math.max(1, image.width), Math.abs(x2 - x1)), height = Math.max(1 / Math.max(1, image.height), Math.abs(y2 - y1))
        regionX.text = Math.min(left, 1 - width).toFixed(5); regionY.text = Math.min(top, 1 - height).toFixed(5)
        regionWidth.text = width.toFixed(5); regionHeight.text = height.toFixed(5); sampled = ({}); error = ""
    }
    function syncEffect() {
        if (changingSelection || frameOwner === effectId) return
        frameOwner = effectId; if (frameField) frameField.text = String(firstFrame); sampled = ({}); error = ""
    }
    onEffectIdChanged: syncEffect()
    onChangingSelectionChanged: if (!changingSelection) syncEffect()
    onReferenceImageChanged: sampled = ({})
    Label { text: qsTr("色键取色与边缘") }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("读取当前帧后，在画面中拖出纯背景区域，或输入比例选区取色。参照已完成显示转换，透明处为黑底；请避开主体和黑边。取色后调整颜色容差、过渡、前景收缩／扩展、羽化和去溢色。保存后播放可检查透明区域与下方轨道的背景合成。") }
    Label { text: qsTr("原素材帧号") }
    TextField { id: frameField; objectName: "sequenceChromaFrame"; Layout.fillWidth: true; text: String(editor.firstFrame)
        Accessible.name: qsTr("色键取色的原素材帧号"); onTextEdited: editor.editing() }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { objectName: "previousSequenceChromaFrame"; text: qsTr("上一帧"); Accessible.name: text; enabled: editor.validFrame && editor.frame > editor.firstFrame
            onClicked: frameField.text = String(editor.frame - 1) }
        Button { objectName: "nextSequenceChromaFrame"; text: qsTr("下一帧"); Accessible.name: text; enabled: editor.validFrame && editor.frame + 1 < editor.endFrame
            onClicked: frameField.text = String(editor.frame + 1) }
    }
    Item { Layout.fillWidth: true; Layout.preferredHeight: Math.min(330, width / editor.aspect)
        Item { id: plane; anchors.centerIn: parent; width: Math.min(parent.width, parent.height * editor.aspect); height: width / editor.aspect; clip: true
            Rectangle { anchors.fill: parent; color: "#141619" }
            Image { id: image; objectName: "sequenceChromaReferenceImage"; anchors.fill: parent; source: editor.referenceImage; fillMode: Image.Stretch; cache: false
                activeFocusOnTab: true; Accessible.role: Accessible.Graphic; Accessible.name: qsTr("色键取色素材参照，区域可通过下方坐标输入调整")
                onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { if (image.activeFocus) FocusNavigation.reveal(image) }) }
            Label { anchors.centerIn: parent; text: qsTr("请先读取当前帧参照"); visible: !editor.referenceImage.length }
            Rectangle { objectName: "sequenceChromaSelection"; visible: editor.validRegion && editor.referenceImage.length > 0
                x: editor.validRegion ? editor.region.x * plane.width : 0; y: editor.validRegion ? editor.region.y * plane.height : 0
                width: editor.validRegion ? editor.region.width * plane.width : 0; height: editor.validRegion ? editor.region.height * plane.height : 0
                color: "#224AB4DD"; border.color: Theme.accent; border.width: 2 }
            MouseArea { objectName: "sequenceChromaPointer"; anchors.fill: parent; preventStealing: true; enabled: editor.referenceImage.length > 0
                property real startX: 0; property real startY: 0
                onPressed: function(mouse) { image.forceActiveFocus(); startX = mouse.x / width; startY = mouse.y / height }
                onPositionChanged: function(mouse) { if (pressed) editor.selectRegion(startX, startY, Math.max(0, Math.min(1, mouse.x / width)), Math.max(0, Math.min(1, mouse.y / height))) }
                onReleased: function(mouse) { editor.selectRegion(startX, startY, Math.max(0, Math.min(1, mouse.x / width)), Math.max(0, Math.min(1, mouse.y / height))) }
            }
            Rectangle { anchors.fill: parent; color: "transparent"; border.color: image.activeFocus ? Theme.accent : "#555B64"; border.width: image.activeFocus ? 2 : 1 }
        }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("取色区域：左、上、宽、高（0–1 的画幅比例）") }
    TextField { id: regionX; objectName: "sequenceChromaRegionX"; Layout.fillWidth: true; text: ".1"; Accessible.name: qsTr("取色区域左侧比例") }
    TextField { id: regionY; objectName: "sequenceChromaRegionY"; Layout.fillWidth: true; text: ".1"; Accessible.name: qsTr("取色区域顶部比例") }
    TextField { id: regionWidth; objectName: "sequenceChromaRegionWidth"; Layout.fillWidth: true; text: ".1"; Accessible.name: qsTr("取色区域宽度比例") }
    TextField { id: regionHeight; objectName: "sequenceChromaRegionHeight"; Layout.fillWidth: true; text: ".1"; Accessible.name: qsTr("取色区域高度比例") }
    Button { objectName: "sampleSequenceChromaColor"; text: qsTr("用选区设置背景颜色"); Accessible.name: text
        enabled: editor.validRegion && editor.validFrame && editor.referenceImage.length > 0 && !sequenceEffectReferenceController.busy
        onClicked: editor.sampleRegion() }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
        text: editor.sampled.ready ? qsTr("已读取 %1 个像素。已有取色动画时更新当前原素材帧，否则更新固定背景色。").arg(editor.sampled.visiblePixels) : "" }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.warning; text: editor.error }
}
