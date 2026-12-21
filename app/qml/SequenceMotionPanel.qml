import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: panel; objectName: "sequenceMotionPanel"
    required property var projects
    property var selectionBaseline: ({})
    property string clipId: ""
    property var effects: []
    property var effect: ({})
    property bool active: false
    property bool changingSelection: false
    property string imageSource: ""
    property real aspect: 16 / 9
    property string owner: ""
    property bool initializing: false
    property string error: ""
    readonly property var controller: sequenceMotionController
    readonly property bool regionMode: effect.kind === "trackedMask"
    readonly property real frame: number(frameField.text)
    readonly property bool editingSeed: regionMode && seedEdit.checked && Boolean(effect.motion)
    readonly property real referenceFrame: editingSeed ? effect.motion.firstFrame : frame
    readonly property var region: ({x:number(regionX.text), y:number(regionY.text), width:number(regionWidth.text), height:number(regionHeight.text)})
    readonly property var options: ({firstFrame:number(first.text), endFrame:number(last.text), maximumDimension:[320,640,1280][dimension.currentIndex],
        x:region.x, y:region.y, width:region.width, height:region.height})
    readonly property string request: JSON.stringify([active, selectionBaseline, clipId, effect.id, effects, options])
    readonly property var stored: active ? controller.inspectStored(selectionBaseline,clipId,effect.id || "",effects,frame) : ({})
    readonly property var details: Object.keys(controller.summary).length ? controller.summary : (stored.summary || ({}))
    readonly property var sample: Object.keys(controller.summary).length
        ? controller.observation(controller.requestKey,frame) : (stored.observation || ({}))
    signal effectsAdopted(var value)
    function number(text) { return text.trim().length ? Number(text) : NaN }
    function syncEffect() {
        if (changingSelection || initializing || !first || !last || !effect.id || owner === effect.id) return
        initializing = true; owner = effect.id
        var track = effect.motion || ({}), r = track.region || [.25,.25,.25,.25]
        first.text = String(track.firstFrame === undefined ? effect.firstFrame : track.firstFrame)
        last.text = String(track.endFrame === undefined ? Math.min(effect.endFrame,Number(first.text)+10000) : track.endFrame)
        frameField.text = first.text; dimension.currentIndex = 1
        regionX.text = String(r[0]); regionY.text = String(r[1]); regionWidth.text = String(r[2]); regionHeight.text = String(r[3])
        partial.checked = false; resetSeed.checked = false; seedEdit.checked = false; error = ""; initializing = false
    }
    function syncSelection() {
        if (changingSelection || initializing) return
        if (!active || !effect.id) { controller.clear(); return }
        controller.select(selectionBaseline,clipId,effect.id,effects,options)
    }
    function adopt() {
        var value = controller.adopt(controller.requestKey,effects,partial.checked,resetSeed.checked)
        if (!value.ready) { error = value.error || ""; return }
        error = qsTr("轨迹已放入待保存效果；请继续预览差异并确认保存。")
        effectsAdopted(value.effects); resetSeed.checked = false
    }
    onRequestChanged: syncSelection()
    // 初始化字段与请求绑定分开，避免切换效果时请求变化又同步改写自身依赖。
    onEffectChanged: { syncEffect(); syncSelection() }
    onChangingSelectionChanged: if (!changingSelection) { syncEffect(); syncSelection() }
    Component.onCompleted: { syncEffect(); syncSelection() }
    Component.onDestruction: if (controller) controller.clear()
    Connections { target: panel.controller
        function onChanged() { if (partial && panel.controller.status !== "partial") partial.checked = false; if (limited && panel.controller.status !== "confirmation_required") limited.checked = false }
    }
    Label { text: panel.regionMode ? qsTr("对象区域跟踪") : qsTr("画面稳定") }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("分析连续原素材帧，不受时间线变速和倒放影响。先检查轨迹候选，再采用并保存；丢失后不会沿用最后位置。金色轨迹为分析原始结果，位置／尺寸等修偏在上方参数中设置，可逐帧添加关键帧。") }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: !panel.regionMode
        text: qsTr("平滑模式保留镜头移动趋势，锁定模式对齐分析起帧。稳定可能露出透明边缘；放大可裁去边缘，同时损失画面范围。") }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: panel.stored.valid ? Theme.text : Theme.warning; textFormat: Text.PlainText
        text: panel.stored.valid ? qsTr("已采用轨迹仍匹配当前原件、画幅和前置效果；修改后仍须保存。") : (panel.stored.error || "") }
    Label { text: qsTr("分析范围：原素材起帧（含）／终帧（不含），2–10000 帧") }
    TextField { id: first; objectName: "sequenceMotionFirstFrame"; Layout.fillWidth: true; text: "0"; Accessible.name: qsTr("运动分析原素材起帧") }
    TextField { id: last; objectName: "sequenceMotionEndFrame"; Layout.fillWidth: true; text: "2"; Accessible.name: qsTr("运动分析原素材终帧，不含") }
    ComboBox { id: dimension; objectName: "sequenceMotionDimension"; Layout.fillWidth: true
        model: [qsTr("320 像素长边（较快）"),qsTr("640 像素长边"),qsTr("1280 像素长边（较细）")]; currentIndex: 1; Accessible.name: qsTr("运动分析画面尺寸") }
    ColumnLayout { Layout.fillWidth: true; visible: panel.regionMode
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("跟踪区域以分析起帧为准。读取起帧参照后拖出主体框，或填写左／上／宽／高的画幅比例（0–1）。") }
        TextField { id: regionX; objectName: "sequenceMotionRegionX"; Layout.fillWidth: true; text: ".25"; Accessible.name: qsTr("跟踪区域左侧比例") }
        TextField { id: regionY; objectName: "sequenceMotionRegionY"; Layout.fillWidth: true; text: ".25"; Accessible.name: qsTr("跟踪区域顶部比例") }
        TextField { id: regionWidth; objectName: "sequenceMotionRegionWidth"; Layout.fillWidth: true; text: ".25"; Accessible.name: qsTr("跟踪区域宽度比例") }
        TextField { id: regionHeight; objectName: "sequenceMotionRegionHeight"; Layout.fillWidth: true; text: ".25"; Accessible.name: qsTr("跟踪区域高度比例") }
        Button { objectName: "inspectSequenceMotionSeed"; text: qsTr("定位分析起帧以选择区域"); Accessible.name: text
            onClicked: { seedEdit.checked = false; frameField.text = first.text } }
    }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { primaryAction: true; objectName: "startSequenceMotion"; text: qsTr("分析／重新分析"); Accessible.name: text
            enabled: panel.active && panel.controller.selected && !panel.projects.audioIoBusy && !panel.controller.busy
            onClicked: { panel.error = ""; panel.controller.start() } }
        Button { objectName: "cancelSequenceMotion"; text: qsTr("取消分析"); Accessible.name: text; enabled: panel.controller.busy; onClicked: panel.controller.cancel() }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: panel.controller.message }
    Repeater { model: panel.controller.compatibility.sources || []
        Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
            text: (modelData.sourceName || "") + "：" + (modelData.description || "") }
    }
    CheckBox { id: limited; objectName: "acceptSequenceMotionLimit"; visible: panel.controller.status === "confirmation_required"
        text: qsTr("已了解当前来源的显示转换与有限支持说明"); Accessible.name: text
        Layout.fillWidth: true; contentItem: Label { text: parent.text; wrapMode: Text.Wrap; leftPadding: 40 } }
    Button { objectName: "confirmSequenceMotionLimit"; visible: limited.visible; enabled: limited.checked && !panel.projects.audioIoBusy
        text: qsTr("确认限制并分析"); Accessible.name: text
        onClicked: panel.controller.confirmLimited(panel.controller.compatibility.digest || "",limited.checked) }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
        text: panel.details.locatedFrames === undefined ? "" : qsTr("已定位 %1 帧，成功范围 [%2, %3)。%4")
            .arg(panel.details.locatedFrames).arg(panel.details.firstFrame).arg(panel.details.locatedEndFrame)
            .arg(panel.details.complete ? qsTr("分析范围内全部定位。") : qsTr("后续帧丢失：") + (panel.details.reason || "")) }
    Label { text: qsTr("逐帧检查：原素材帧号（切帧后重新读取上方素材参照）") }
    TextField { id: frameField; objectName: "sequenceMotionInspectFrame"; Layout.fillWidth: true; text: "0"; Accessible.name: qsTr("运动轨迹检查原素材帧号") }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { objectName: "previousSequenceMotionFrame"; text: qsTr("上一帧"); Accessible.name: text; enabled: Number.isInteger(panel.frame) && panel.frame > panel.effect.firstFrame
            onClicked: frameField.text = String(panel.frame-1) }
        Button { objectName: "nextSequenceMotionFrame"; text: qsTr("下一帧"); Accessible.name: text; enabled: Number.isInteger(panel.frame) && panel.frame+1 < panel.effect.endFrame
            onClicked: frameField.text = String(panel.frame+1) }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
        text: panel.sample.frame === undefined ? qsTr("此帧没有可用轨迹观测。") : panel.sample.located
            ? qsTr("第 %1 帧已定位；显示原始轨迹，修偏后的画面请在保存后预览。").arg(panel.frame)
            : qsTr("第 %1 帧跟踪丢失：%2").arg(panel.frame).arg(panel.sample.reason || "") }
    SequenceMotionView { visible: !panel.editingSeed; aspect: panel.aspect; imageSource: panel.imageSource
        sample: panel.sample; path: panel.details.path || []; region: panel.region
        selecting: panel.regionMode && panel.frame === panel.options.firstFrame && !panel.controller.busy
        onRegionSelected: function(x,y,width,height) {
            panel.initializing = true
            regionX.text = x.toFixed(6); regionY.text = y.toFixed(6); regionWidth.text = width.toFixed(6); regionHeight.text = height.toFixed(6)
            panel.initializing = false; panel.syncSelection()
        }
    }
    CheckBox { id: partial; objectName: "acceptSequenceMotionPartial"; visible: panel.controller.status === "partial"
        text: qsTr("只采用已定位范围，并将效果终帧缩至丢失帧之前"); Accessible.name: text
        Layout.fillWidth: true; contentItem: Label { text: parent.text; wrapMode: Text.Wrap; leftPadding: 40 } }
    CheckBox { id: resetSeed; objectName: "resetSequenceMotionSeed"; visible: panel.regionMode
        text: qsTr("采用时按本次起帧选区重建遮罩轮廓，并清除形状关键帧"); Accessible.name: text
        Layout.fillWidth: true; contentItem: Label { text: parent.text; wrapMode: Text.Wrap; leftPadding: 40 } }
    Button { objectName: "adoptSequenceMotion"; text: qsTr("采用轨迹到待保存效果"); Accessible.name: text
        enabled: !panel.projects.audioIoBusy && (panel.controller.status === "ready" || (panel.controller.status === "partial" && partial.checked))
        onClicked: panel.adopt() }
    CheckBox { id: seedEdit; objectName: "editSequenceMotionSeedMask"; visible: panel.regionMode && Boolean(panel.effect.motion)
        text: qsTr("编辑种子坐标中的遮罩轮廓／形状关键帧"); Accessible.name: text
        Layout.fillWidth: true; contentItem: Label { text: parent.text; wrapMode: Text.Wrap; leftPadding: 40 } }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.warning; textFormat: Text.PlainText; text: panel.error }
}
