import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: control
    required property var projects
    required property var shot
    property string localError: ""
    property var pendingShot: null
    property string pendingProjectId: ""
    property string pendingEpisodeId: ""

    function rememberTarget() {
        pendingShot = JSON.parse(JSON.stringify(shot))
        pendingProjectId = projects.currentProjectId
        pendingEpisodeId = projects.currentEpisodeId
        localError = ""
    }
    function selectedIndex() {
        return projects.shotWorkflowStatuses.findIndex(entry => entry.key === shot.workflowStatus)
    }

    RowLayout {
        Layout.fillWidth: true
        Label { text: qsTr("制作进度") }
        ComboBox {
            id: statusCombo
            objectName: "shotWorkflow_" + control.shot.id
            Layout.preferredWidth: 150
            model: control.projects.shotWorkflowStatuses
            textRole: "label"
            currentIndex: control.selectedIndex()
            Accessible.name: qsTr("%1的制作进度").arg(control.shot.title)
            Accessible.description: qsTr("人工进度标记，不会发起生成或确认正文")
            onPressedChanged: if (pressed && !popup.visible) control.rememberTarget()
            Keys.priority: Keys.BeforeItem
            Keys.onPressed: event => {
                if (!popup.visible) control.rememberTarget()
            }
            Connections {
                target: statusCombo.popup
                function onOpened() { control.rememberTarget() }
            }
            onActivated: {
                if (!control.pendingShot) control.rememberTarget()
                var accepted = control.projects.setShotWorkflowStatus(
                    control.pendingProjectId, control.pendingEpisodeId,
                    control.pendingShot, model[currentIndex].key)
                if (!accepted) control.localError = control.projects.errorMessage
                control.pendingShot = null
                currentIndex = Qt.binding(function() { return control.selectedIndex() })
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("人工标记，不会触发生成")
            wrapMode: Text.Wrap
            font.pixelSize: 12
        }
    }
    Label {
        objectName: "shotWorkflowError_" + control.shot.id
        Layout.fillWidth: true
        visible: control.localError !== ""
        text: control.localError
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        Accessible.name: qsTr("制作进度设置提示")
    }
}
