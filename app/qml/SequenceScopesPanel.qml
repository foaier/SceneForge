import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: panel
    required property var scopes
    property bool multicam: false
    CheckBox { objectName: "enableSequenceScopes"; text: qsTr("显示画面分析"); Accessible.name: text
        checked: panel.scopes.enabled; onToggled: panel.scopes.enabled = checked }
    ColumnLayout {
        Layout.fillWidth: true; visible: panel.scopes.enabled
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("分析已转换的 SDR 预览画面，包含图形和已合成字幕。数值为 0–255 显示编码，不是原始 HDR 亮度或 IRE；黑色边框纳入统计。暂停后可逐帧检查，修改效果并保存后重新预览。") }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; visible: panel.multicam
            text: qsTr("多机位模式分析整个预览拼图；检查正式剪辑画面请返回普通序列预览。") }
        Label { objectName: "sequenceScopesStatus"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: panel.scopes.message; Accessible.name: text }
        Image { objectName: "sequenceScopesFrame"; Layout.fillWidth: true; Layout.preferredHeight: 140; visible: panel.scopes.ready
            fillMode: Image.PreserveAspectFit; cache: false; asynchronous: false
            source: panel.scopes.ready ? "image://sequence-scopes/frame/" + panel.scopes.revision : ""
            Accessible.name: qsTr("分析所用的第 %1 帧画面").arg(panel.scopes.frameNumber); Accessible.role: Accessible.Graphic }
        ComboBox { id: view; objectName: "sequenceScopesView"; Layout.fillWidth: true; model: [qsTr("RGB／亮度直方图"), qsTr("亮度波形")]; Accessible.name: qsTr("画面分析视图") }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap
            text: view.currentIndex === 0 ? qsTr("横轴：0（黑）至 255（白）；纵轴：对数像素频数。红／绿／蓝线为各通道，白线为显示亮度。")
                : qsTr("横轴：画面从左到右；纵轴：下方 0（黑）至上方 255（白）。越亮表示该位置的像素越多（对数密度）。") }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 210; color: "#16181B"; border.color: plot.activeFocus ? Theme.accent : Theme.border; border.width: plot.activeFocus ? 2 : 1
            Image { id: plot; objectName: "sequenceScopesPlot"; anchors.fill: parent; anchors.margins: 2; fillMode: Image.Stretch; cache: false; asynchronous: false; activeFocusOnTab: true
                source: panel.scopes.ready ? "image://sequence-scopes/" + (view.currentIndex === 0 ? "histogram/" : "waveform/") + panel.scopes.revision : ""
                Accessible.role: Accessible.Graphic; Accessible.name: view.currentText + "；" + panel.scopes.message }
            Label { anchors.centerIn: parent; visible: !panel.scopes.ready; text: qsTr("等待当前帧分析完成"); color: Theme.secondary }
        }
    }
}
