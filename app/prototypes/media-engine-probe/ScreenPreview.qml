import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import SceneForge.Probe 1.0

ApplicationWindow {
    id: window
    width: 920
    height: 620
    visible: true
    title: "镜造 · 媒体播放原型"
    color: "#191b1f"
    palette.window: "#191b1f"
    palette.windowText: "#e3e6ec"
    palette.base: "#24272d"
    palette.button: "#30343c"
    palette.buttonText: "#edf0f5"
    palette.highlight: "#7195cc"
    palette.highlightedText: "#ffffff"
    onClosing: playback.stop()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 12
        Label { text: playback.fourViews ? "四路文件与代理切换验证" : "多镜头播放验证"; font.pixelSize: 23; font.bold: true }
        Label {
            text: "独立原型  ·  " + playback.rate + "/1001 fps  ·  设备静音输出"
            color: "#b3bac5"
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#101114"
            border.color: "#3a3e47"
            ScreenFrame {
                id: picture
                objectName: "picture"
                anchors.centerIn: parent
                width: Math.min(640, parent.width - 16, (parent.height - 16) * 16 / 9)
                height: width * 9 / 16
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 3
            Rectangle {
                Layout.preferredWidth: 340
                Layout.fillWidth: true
                height: 28
                color: "#344c67"
                Label { anchors.centerIn: parent; text: "镜头一 · 从源帧 5 开始" }
            }
            Rectangle {
                Layout.preferredWidth: 90
                height: 28
                color: "#30333a"
                Label { anchors.centerIn: parent; text: "3 帧空白" }
            }
            Rectangle {
                Layout.preferredWidth: 340
                Layout.fillWidth: true
                height: 28
                color: "#3e5262"
                Label { anchors.centerIn: parent; text: "镜头二 · 从源帧 9 开始" }
            }
        }
        RowLayout {
            Button { objectName: "play"; text: "从头播放"; onClicked: playback.start() }
            Button {
                objectName: "pause"
                text: playback.pauseRequested ? "继续" : "暂停"
                enabled: playback.busy
                onClicked: playback.togglePause()
            }
            Button { objectName: "stop"; text: "停止"; onClicked: playback.stop() }
            Button { objectName: "second"; text: "定位镜头二"; onClicked: playback.seek(playback.secondStart + 2) }
            Button { objectName: "gap"; text: "定位空白"; onClicked: playback.seek(playback.firstEnd) }
            Button { objectName: "first"; text: "定位镜头一"; onClicked: playback.seek(1) }
            Item { Layout.fillWidth: true }
        }
        Button {
            objectName: "proxy"
            visible: playback.fourViews
            text: playback.usingProxy ? "当前：360p 代理 · 改用 1080p 原件" : "当前：1080p 原件 · 改用 360p 代理"
            onClicked: playback.toggleProxy()
        }
        Label {
            text: playback.status + (playback.frame >= 0 ? "   ·   序列帧 " + playback.frame : "")
            color: "#e3e6ec"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
        Label {
            text: "画面条纹用于核对源镜头与帧号。此窗口用于引擎验证，尚未接入作品时间线。"
            color: "#aeb6c3"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
    }
}
