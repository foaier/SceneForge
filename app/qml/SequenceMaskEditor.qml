import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "Forge"

ColumnLayout {
    id: editor; objectName: "sequenceMaskEditor"
    property var mask: ({})
    property string effectId: ""
    property bool changingSelection: false
    property string frameOwner: ""
    property string referenceImage: ""
    property string referenceNote: ""
    property double firstFrame: 0
    property double endFrame: 1
    property real aspect: 16 / 9
    property string error: ""
    property int contourIndex: 0
    property int pointIndex: 0
    readonly property real frame: frameField.text.trim().length ? Number(frameField.text) : NaN
    readonly property var sample: visible && mask.contours ? maskGeometryController.sample(mask, frame, firstFrame, endFrame, aspect) : ({ready:false})
    readonly property var contours: sample.contours || []
    readonly property var contour: contours[contourIndex] || ({points:[]})
    readonly property var point: contour.points[pointIndex] || [0, 0]
    readonly property var exactKey: (mask.keys || []).find(function(key) { return key.frame === editor.frame }) || ({})
    signal maskEdited(var value)
    signal editing()
    function clone(value) { return JSON.parse(JSON.stringify(value)) }
    function commit(next) {
        var result = maskGeometryController.sample(next, frame, firstFrame, endFrame, aspect)
        if (!result.ready) { error = result.error || ""; return false }
        error = ""; maskEdited(next); return true
    }
    function keyFor(next, shapes) {
        var key = {frame:frame, interpolation:["linear", "hold", "smooth"][interpolation.currentIndex], contours:shapes}
        next.keys = (next.keys || []).filter(function(value) { return value.frame !== editor.frame })
        next.keys.push(key); next.keys.sort(function(a, b) { return a.frame - b.frame })
    }
    function updateContours(shapes) {
        if (!sample.ready) return false
        var next = clone(mask)
        if (next.keys.length) keyFor(next, shapes); else next.contours = shapes
        return commit(next)
    }
    function movePoint(x, y) {
        if (!Number.isFinite(x) || !Number.isFinite(y) || !contour.points.length) { error = qsTr("顶点坐标须为有限数字。"); return }
        var shapes = clone(contours); shapes[contourIndex].points[pointIndex] = [x, y]; updateContours(shapes)
    }
    function addContour() {
        var next = clone(contours), value = maskGeometryController.newContour(shape.currentIndex ? "ellipse" : "rectangle")
        next.push(value); if (updateContours(next)) { contourIndex = next.length - 1; pointIndex = 0 }
    }
    function insertPoint() {
        var next = clone(contours), points = next[contourIndex].points, a = points[pointIndex], b = points[(pointIndex + 1) % points.length]
        points.splice(pointIndex + 1, 0, [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2])
        if (updateContours(next)) pointIndex += 1
    }
    function deletePoint() {
        var next = clone(contours); next[contourIndex].points.splice(pointIndex, 1)
        if (updateContours(next)) pointIndex = Math.min(pointIndex, next[contourIndex].points.length - 1)
    }
    function deleteContour() {
        var next = clone(contours); next.splice(contourIndex, 1)
        if (updateContours(next)) { contourIndex = Math.min(contourIndex, next.length - 1); pointIndex = 0 }
    }
    function saveKey() {
        if (!sample.ready) return
        var next = clone(mask); keyFor(next, clone(contours)); commit(next)
    }
    function deleteKey() {
        var next = clone(mask); next.keys = next.keys.filter(function(key) { return key.frame !== editor.frame }); commit(next)
    }
    function number(text) { return text.trim().length ? Number(text) : NaN }
    function syncEffect() {
        if (changingSelection || frameOwner === effectId) return
        frameOwner = effectId; if (frameField) frameField.text = String(firstFrame); error = ""; contourIndex = 0; pointIndex = 0
    }
    onEffectIdChanged: syncEffect()
    function syncGeometry() {
        if (changingSelection) return
        contourIndex = Math.min(contourIndex, Math.max(0, contours.length - 1)); pointIndex = Math.min(pointIndex, Math.max(0, contour.points.length - 1)); if (canvas) canvas.requestPaint()
    }
    onChangingSelectionChanged: if (!changingSelection) { syncEffect(); syncGeometry() }
    onMaskChanged: syncGeometry()
    Label { text: qsTr("遮罩形状与逐帧修整") }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap
        text: editor.referenceNote.length ? editor.referenceNote : editor.referenceImage.length ? qsTr("轮廓叠加在当前效果之前的素材参照上。此处不执行当前遮罩或羽化，保存后可播放完整合成。重叠轮廓形成孔洞；已有形状动画时，修改顶点会更新当前帧关键帧。")
            : qsTr("白色为保留区域，棋盘格为透明区域；尚未读取当前帧素材参照。重叠轮廓按奇偶规则形成孔洞。有形状关键帧时，修改顶点会在当前原素材帧创建或更新关键帧。") }
    TextField { id: frameField; objectName: "sequenceMaskFrame"; Layout.fillWidth: true; text: String(editor.firstFrame)
        Accessible.name: qsTr("遮罩原素材帧号"); onTextEdited: editor.editing() }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { objectName: "previousSequenceMaskFrame"; text: qsTr("上一帧"); Accessible.name: text; enabled: editor.sample.ready && editor.frame > editor.firstFrame
            onClicked: frameField.text = String(editor.frame - 1) }
        Button { objectName: "nextSequenceMaskFrame"; text: qsTr("下一帧"); Accessible.name: text; enabled: editor.sample.ready && editor.frame + 1 < editor.endFrame
            onClicked: frameField.text = String(editor.frame + 1) }
    }
    ComboBox { id: keyList; objectName: "sequenceMaskKeys"; Layout.fillWidth: true
        model: (editor.mask.keys || []).map(function(key) { return qsTr("原素材第 %1 帧 · %2").arg(key.frame).arg(key.interpolation === "hold" ? qsTr("保持") : key.interpolation === "smooth" ? qsTr("平滑") : qsTr("线性")) })
        Accessible.name: qsTr("遮罩形状关键帧"); onActivated: frameField.text = String(editor.mask.keys[currentIndex].frame) }
    ComboBox { id: interpolation; objectName: "sequenceMaskInterpolation"; Layout.fillWidth: true
        model: [qsTr("线性变化"), qsTr("保持到下一关键帧"), qsTr("平滑起止")]
        currentIndex: ["linear", "hold", "smooth"].indexOf(editor.exactKey.interpolation || "linear")
        Accessible.name: qsTr("遮罩到下一关键帧的插值方式") }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { objectName: "saveSequenceMaskKey"; text: qsTr("添加／更新形状关键帧"); Accessible.name: text; enabled: editor.sample.ready; onClicked: editor.saveKey() }
        Button { objectName: "removeSequenceMaskKey"; text: qsTr("删除当前形状关键帧"); Accessible.name: text; enabled: editor.exactKey.frame !== undefined; onClicked: editor.deleteKey() }
        Button { objectName: "freezeSequenceMaskShape"; text: qsTr("将当前形状固定到整个范围"); Accessible.name: text; enabled: editor.sample.ready && (editor.mask.keys || []).length > 0
            onClicked: { var next = editor.clone(editor.mask); next.contours = editor.clone(editor.contours); next.keys = []; editor.commit(next) } }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap
        text: qsTr("增删轮廓或顶点前，请把相邻动画区间改为“保持”；线性和平滑区间要求顶点一一对应。选中顶点后可拖动、输入坐标，或在示意图中用方向键微调（Shift 更精细）。") }
    CheckBox { objectName: "invertSequenceMask"; text: qsTr("反选保留与透明区域"); Accessible.name: text; checked: Boolean(editor.mask.inverted)
        onClicked: { var next = editor.clone(editor.mask); next.inverted = checked; editor.commit(next) } }
    Item { id: board; Layout.fillWidth: true; Layout.preferredHeight: Math.min(360, width / editor.aspect); clip: true
        // 按实际画幅居中显示，避免横竖片都被拉成正方形。
        Item { id: plane; anchors.centerIn: parent; width: Math.min(parent.width, parent.height * editor.aspect); height: width / editor.aspect
            Canvas { id: checker; anchors.fill: parent
                onWidthChanged: requestPaint(); onHeightChanged: requestPaint()
                onPaint: { var c = getContext("2d"); c.reset(); for (var y = 0; y < height; y += 12) for (var x = 0; x < width; x += 12) { c.fillStyle = ((x / 12 + y / 12) % 2) ? "#34373B" : "#222427"; c.fillRect(x, y, 12, 12) } } }
            Image { objectName: "sequenceMaskShapeImage"; anchors.fill: parent; source: editor.sample.preview || ""; cache: false; fillMode: Image.Stretch; visible: !editor.referenceImage.length }
            Image { objectName: "sequenceMaskReferenceImage"; anchors.fill: parent; source: editor.referenceImage; cache: false; fillMode: Image.Stretch; visible: editor.referenceImage.length > 0 }
            Canvas { id: canvas; objectName: "sequenceMaskCanvas"; anchors.fill: parent; activeFocusOnTab: true
                // 动态显示面板后先等布局更新，再把键盘编辑画布带入可视区。
                onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { if (canvas.activeFocus) FocusNavigation.reveal(canvas) })
                Accessible.role: Accessible.Graphic; Accessible.name: (editor.referenceImage.length ? qsTr("素材参照上的遮罩轮廓；") : qsTr("遮罩形状示意；")) + qsTr("轮廓 %1，顶点 %2，坐标 %3、%4").arg(editor.contourIndex + 1).arg(editor.pointIndex + 1).arg(editor.point[0]).arg(editor.point[1])
                property var shapes: editor.contours
                property int selectedContour: editor.contourIndex
                property int selectedPoint: editor.pointIndex
                onShapesChanged: requestPaint(); onSelectedContourChanged: requestPaint(); onSelectedPointChanged: requestPaint()
                onWidthChanged: requestPaint(); onHeightChanged: requestPaint()
                Keys.onPressed: function(event) {
                    var dx = event.key === Qt.Key_Right ? 1 : event.key === Qt.Key_Left ? -1 : 0
                    var dy = event.key === Qt.Key_Down ? 1 : event.key === Qt.Key_Up ? -1 : 0
                    if (dx || dy) { var step = event.modifiers & Qt.ShiftModifier ? .001 : .01; editor.movePoint(editor.point[0] + dx * step, editor.point[1] + dy * step); event.accepted = true }
                }
                onPaint: {
                    var c = getContext("2d"); c.reset(); c.lineWidth = 1.5
                    for (var n = 0; n < shapes.length; ++n) {
                        var points = shapes[n].points; c.strokeStyle = n === selectedContour ? Theme.accent : "#777F8A"; c.beginPath()
                        for (var p = 0; p < points.length; ++p) { var x = points[p][0] * width, y = points[p][1] * height; if (p === 0) c.moveTo(x, y); else c.lineTo(x, y) }
                        c.closePath(); c.stroke()
                        if (n === selectedContour) for (var v = 0; v < points.length; ++v) { c.fillStyle = v === selectedPoint ? Theme.accent : "#334C61"; c.beginPath(); c.arc(points[v][0] * width, points[v][1] * height, v === selectedPoint ? 5 : 3, 0, 2 * Math.PI); c.fill() }
                    }
                }
                Rectangle { anchors.fill: parent; color: "transparent"; border.width: canvas.activeFocus ? 2 : 1; border.color: canvas.activeFocus ? Theme.accent : "#555B64" }
                MouseArea { objectName: "sequenceMaskPointer"; anchors.fill: parent; preventStealing: true; property bool dragging: false
                    onPressed: function(mouse) {
                        canvas.forceActiveFocus(); var distance = 14 * 14, found = false
                        for (var n = 0; n < editor.contours.length; ++n) for (var p = 0; p < editor.contours[n].points.length; ++p) {
                            var point = editor.contours[n].points[p], dx = point[0] * width - mouse.x, dy = point[1] * height - mouse.y, d = dx * dx + dy * dy
                            if (d < distance) { distance = d; editor.contourIndex = n; editor.pointIndex = p; found = true }
                        }
                        dragging = found
                    }
                    onPositionChanged: function(mouse) { if (pressed && dragging) editor.movePoint(Math.max(0, Math.min(1, mouse.x / width)), Math.max(0, Math.min(1, mouse.y / height))) }
                    onReleased: dragging = false
                    onCanceled: dragging = false
                }
            }
        }
    }
    ComboBox { objectName: "sequenceMaskContour"; Layout.fillWidth: true; model: editor.contours.map(function(value, i) { return qsTr("轮廓 %1（%2 个顶点）").arg(i + 1).arg(value.points.length) })
        currentIndex: editor.contourIndex; Accessible.name: qsTr("遮罩轮廓"); onActivated: { editor.contourIndex = currentIndex; editor.pointIndex = 0 } }
    ComboBox { objectName: "sequenceMaskPoint"; Layout.fillWidth: true; model: editor.contour.points.map(function(value, i) { return qsTr("顶点 %1：%2、%3").arg(i + 1).arg(value[0]).arg(value[1]) })
        currentIndex: editor.pointIndex; Accessible.name: qsTr("遮罩顶点"); onActivated: editor.pointIndex = currentIndex }
    Label { text: qsTr("顶点坐标：0 为左／上，1 为右／下；可输入 -4 至 4。") }
    TextField { id: pointX; objectName: "sequenceMaskPointX"; Layout.fillWidth: true; text: String(editor.point[0]); Accessible.name: qsTr("遮罩顶点水平比例"); onTextEdited: editor.editing() }
    TextField { id: pointY; objectName: "sequenceMaskPointY"; Layout.fillWidth: true; text: String(editor.point[1]); Accessible.name: qsTr("遮罩顶点垂直比例"); onTextEdited: editor.editing() }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { objectName: "updateSequenceMaskPoint"; text: qsTr("更新顶点坐标"); Accessible.name: text; enabled: editor.sample.ready && editor.contour.points.length > 0
            onClicked: editor.movePoint(editor.number(pointX.text), editor.number(pointY.text)) }
        Button { objectName: "insertSequenceMaskPoint"; text: qsTr("在此顶点后插入中点"); Accessible.name: text; enabled: editor.sample.ready; onClicked: editor.insertPoint() }
        Button { objectName: "removeSequenceMaskPoint"; text: qsTr("删除选中顶点"); Accessible.name: text; enabled: editor.sample.ready && editor.contour.points.length > 3; onClicked: editor.deletePoint() }
    }
    ComboBox { id: shape; objectName: "sequenceMaskNewShape"; Layout.fillWidth: true; model: [qsTr("矩形轮廓"), qsTr("椭圆轮廓")]; Accessible.name: qsTr("新增遮罩轮廓形状") }
    Flow { Layout.fillWidth: true; spacing: 8
        Button { objectName: "addSequenceMaskContour"; text: qsTr("添加轮廓／孔洞"); Accessible.name: text; enabled: editor.sample.ready; onClicked: editor.addContour() }
        Button { objectName: "removeSequenceMaskContour"; text: qsTr("删除选中轮廓"); Accessible.name: text; enabled: editor.sample.ready && editor.contours.length > 1; onClicked: editor.deleteContour() }
    }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.warning; text: editor.error || editor.sample.error || "" }
}
