import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "Forge"

Item {
    id: view; objectName: "sequenceMotionView"
    property string imageSource: ""
    property real aspect: 16 / 9
    property var sample: ({})
    property var path: []
    property var region: ({})
    property bool selecting: false
    signal regionSelected(real x, real y, real width, real height)
    Layout.fillWidth: true
    Layout.preferredHeight: Math.min(300, width / aspect)
    onSampleChanged: canvas.requestPaint()
    onPathChanged: canvas.requestPaint()
    onRegionChanged: canvas.requestPaint()
    onSelectingChanged: canvas.requestPaint()
    Item {
        id: plane; anchors.centerIn: parent
        width: Math.min(parent.width, parent.height * view.aspect); height: width / view.aspect; clip: true
        Rectangle { anchors.fill: parent; color: "#141619" }
        Image {
            id: image; objectName: "sequenceMotionReferenceImage"; anchors.fill: parent
            source: view.imageSource; fillMode: Image.Stretch; cache: false; activeFocusOnTab: true
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("运动分析素材参照；金线为原始轨迹，未叠加手工修偏；跟踪选区可用坐标输入")
            onActiveFocusChanged: if (activeFocus) Qt.callLater(function() { if (image.activeFocus) FocusNavigation.reveal(image) })
        }
        Label { anchors.centerIn: parent; text: qsTr("请读取检查帧的素材参照"); visible: !view.imageSource.length }
        Canvas {
            id: canvas; anchors.fill: parent
            onPaint: {
                var c = getContext("2d"); c.clearRect(0, 0, width, height)
                c.strokeStyle = Theme.accent; c.lineWidth = 2
                if (view.path.length) {
                    c.beginPath(); c.moveTo(view.path[0].x * width, view.path[0].y * height)
                    for (var p of view.path) c.lineTo(p.x * width, p.y * height)
                    c.stroke()
                }
                var r = view.selecting ? view.region : (view.sample.located ? view.sample : ({}))
                if (r.width > 0 && r.height > 0) c.strokeRect(r.x * width, r.y * height, r.width * width, r.height * height)
                else if (view.sample.located && view.sample.transform) {
                    var m = view.sample.transform, corners = [[0,0],[1,0],[1,1],[0,1]]
                    c.beginPath()
                    for (var i = 0; i < corners.length; ++i) {
                        var x = corners[i][0], y = corners[i][1]
                        var px = (m[0]*x+m[1]*y+m[2])*width, py = (m[3]*x+m[4]*y+m[5])*height
                        if (i === 0) c.moveTo(px,py); else c.lineTo(px,py)
                    }
                    c.closePath(); c.stroke()
                }
            }
        }
        MouseArea {
            objectName: "sequenceMotionPointer"; anchors.fill: parent; preventStealing: true
            enabled: view.selecting && image.status === Image.Ready
            property real startX: 0; property real startY: 0
            onPressed: function(mouse) { image.forceActiveFocus(); startX = mouse.x / width; startY = mouse.y / height }
            onReleased: function(mouse) {
                var x = Math.max(0, Math.min(1, mouse.x / width)), y = Math.max(0, Math.min(1, mouse.y / height))
                var w = Math.abs(x-startX), h = Math.abs(y-startY)
                if (w > 0 && h > 0) view.regionSelected(Math.min(x,startX),Math.min(y,startY),w,h)
            }
        }
        Rectangle { anchors.fill: parent; color: "transparent"; border.color: image.activeFocus ? Theme.accent : "#555B64"; border.width: image.activeFocus ? 2 : 1 }
    }
}
