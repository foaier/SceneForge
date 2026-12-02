import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "shotDesignDialog"
    required property var projects
    property var baseline: ({})
    property var design: ({})
    property string projectId: ""
    property string episodeId: ""
    property string localError: ""
    property bool professional: false
    readonly property var fields: [
        { key: "shotSize", label: qsTr("景别"), hint: qsTr("例如：远景、近景、特写") },
        { key: "composition", label: qsTr("构图"), hint: qsTr("例如：人物位于画面左侧") },
        { key: "cameraAngle", label: qsTr("机位 / 角度"), hint: qsTr("例如：平视、低机位仰拍") },
        { key: "cameraMovement", label: qsTr("镜头运动"), hint: qsTr("例如：固定、缓慢推进") },
        { key: "subject", label: qsTr("画面主体"), hint: qsTr("主要角色、物体或环境") },
        { key: "action", label: qsTr("画面动作"), hint: qsTr("画面中可见的动作和变化") },
        { key: "emotion", label: qsTr("情绪"), hint: qsTr("希望画面传递的感受") },
        { key: "soundNotes", label: qsTr("声音提示"), hint: qsTr("对白、旁白、音效或音乐说明") }
    ]
    title: qsTr("镜头设计 · %1").arg(baseline.title || "")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(720, parent.width - 32)
    height: Math.min(660, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.placeholderText: "#9EA2AA"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function showShot(shot) {
        baseline = JSON.parse(JSON.stringify(shot))
        design = Object.assign({}, baseline.design)
        projectId = projects.currentProjectId
        episodeId = projects.currentEpisodeId
        description.text = baseline.description || ""
        duration.text = design.durationSeconds > 0 ? String(design.durationSeconds) : ""
        professional = false
        localError = ""
        open()
    }
    function apply() {
        var value = duration.text.trim()
        if (value !== "" && (!/^(\d+(\.\d*)?|\.\d+)$/.test(value) || !isFinite(Number(value)))) {
            localError = qsTr("预计时长请输入非负秒数，例如 3.5；留空表示待决定。")
            duration.forceActiveFocus(Qt.OtherFocusReason)
            return
        }
        var candidate = Object.assign({}, design)
        candidate.durationSeconds = value === "" ? 0 : Number(value)
        if (projects.updateShotDesign(projectId, episodeId, baseline, description.text, candidate)) close()
        else localError = projects.errorMessage
    }
    function reveal(item) {
        var point = item.mapToItem(form, 0, 0)
        var viewport = scroll.contentItem
        if (point.y < viewport.contentY) viewport.contentY = Math.max(0, point.y - 8)
        else if (point.y + item.height > viewport.contentY + viewport.height)
            viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height,
                                                    point.y + item.height - viewport.height + 8))
    }
    onOpened: description.forceActiveFocus(Qt.PopupFocusReason)
    onClosed: { baseline = ({}); design = ({}); localError = "" }
    Shortcut { sequence: "Escape"; enabled: dialog.visible; onActivated: dialog.close() }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("视图"); Layout.fillWidth: true }
            Switch {
                objectName: "shotProfessionalView"
                text: dialog.professional ? qsTr("专业字段") : qsTr("简化描述")
                checked: dialog.professional
                onToggled: dialog.professional = checked
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("用自己的话描述画面，专业字段可留空。切换视图保留已填写内容，应用后才更新镜头。")
            wrapMode: Text.Wrap
        }
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                id: form
                width: scroll.availableWidth
                spacing: 8
                Label { text: qsTr("画面描述") }
                TextArea {
                    id: description
                    objectName: "shotDesignDescription"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 100
                    wrapMode: TextEdit.Wrap
                    placeholderText: qsTr("画面里有什么、正在发生什么")
                    Accessible.name: qsTr("画面描述")
                    KeyNavigation.priority: KeyNavigation.BeforeItem
                    Keys.onTabPressed: event => { nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason); event.accepted = true }
                    Keys.onBacktabPressed: event => { nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason); event.accepted = true }
                    onActiveFocusChanged: if (activeFocus) dialog.reveal(this)
                }
                Label { text: qsTr("预计时长（秒，留空表示待决定）") }
                TextField {
                    id: duration
                    objectName: "shotDesignDuration"
                    Layout.fillWidth: true
                    placeholderText: qsTr("例如 3.5")
                    Accessible.name: qsTr("预计时长，单位秒")
                    onActiveFocusChanged: if (activeFocus) dialog.reveal(this)
                }
                Repeater {
                    model: dialog.fields
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        visible: dialog.professional
                        Label { text: modelData.label }
                        TextField {
                            objectName: "shotDesign_" + modelData.key
                            Layout.fillWidth: true
                            text: dialog.design[modelData.key] || ""
                            placeholderText: modelData.hint
                            Accessible.name: modelData.label
                            onTextEdited: {
                                var next = Object.assign({}, dialog.design)
                                next[modelData.key] = text
                                dialog.design = next
                            }
                            onActiveFocusChanged: if (activeFocus) dialog.reveal(this)
                        }
                    }
                }
            }
        }
        Label {
            objectName: "shotDesignError"
            Layout.fillWidth: true
            visible: dialog.localError !== ""
            text: dialog.localError
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }
    footer: RowLayout {
        Item { Layout.fillWidth: true }
        Button { objectName: "applyShotDesign"; text: qsTr("应用到镜头"); onClicked: dialog.apply() }
        Button { objectName: "cancelShotDesign"; text: qsTr("取消"); onClicked: dialog.close() }
    }
}
