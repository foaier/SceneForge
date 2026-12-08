import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceAnnotationDialog"
    required property var projects
    property var baseline: ({})
    property string annotationId: ""
    property string positionMode: "frames"
    property bool stale: false
    property string localError: ""
    readonly property var rate: (baseline.sequence || {}).frameRate || {numerator:25, denominator:1}
    readonly property bool editable: !stale && !projects.audioIoBusy
    signal saved()
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(620, parent.width - 32); height: Math.min(640, parent.height - 32)
    title: annotationId.length ? qsTr("编辑标记") : qsTr("添加标记")
    closePolicy: Popup.CloseOnEscape
    onOpened: heading.forceActiveFocus()
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function showAnnotation(value, item) {
        baseline = value; annotationId = item.id || ""; stale = false; localError = ""
        kind.currentIndex = Math.max(0, ["marker", "note", "todo"].indexOf(item.kind || "marker"))
        heading.text = item.title || ""; body.text = item.body || ""
        positionMode = "frames"; mode.currentIndex = 0; position.text = String(item.frame || 0)
        completed.checked = Boolean(item.completed); open()
    }
    function values() {
        return {kind:["marker", "note", "todo"][kind.currentIndex], title:heading.text, body:body.text,
            position:position.text, mode:positionMode, completed:completed.checked}
    }
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) dialog.stale = true }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close()
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ScrollView {
        id: scroll; clip: true; contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth; spacing: 8
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("仅保存到当前剪辑版本。位置相对本版本零点，不随片段移动；也可标在尚未制作的时间位置。") }
            Label { text: qsTr("类型") }
            ComboBox { id: kind; objectName: "annotationKind"; Layout.fillWidth: true; model: [qsTr("时间标记"), qsTr("注释"), qsTr("待办")]
                Accessible.name: qsTr("标记类型"); enabled: dialog.editable; onActivated: { if (currentIndex !== 2) completed.checked = false } }
            Label { text: qsTr("标题（最多 200 字）") }
            TextField { id: heading; objectName: "annotationTitle"; Layout.fillWidth: true; maximumLength: 200
                Accessible.name: qsTr("标记标题"); enabled: dialog.editable }
            Label { text: qsTr("时间位置") }
            ComboBox { id: mode; objectName: "annotationPositionMode"; Layout.fillWidth: true
                model: [qsTr("帧数"), qsTr("时间码 NDF"), qsTr("时间码 DF（29.97 / 59.94）")]
                Accessible.name: qsTr("标记时间输入方式"); enabled: dialog.editable
                onActivated: {
                    var next = ["frames", "ndf", "df"][currentIndex]
                    var result = dialog.projects.convertSequencePosition(position.text, dialog.rate.numerator, dialog.rate.denominator, dialog.positionMode, next)
                    if (result.ok) { dialog.positionMode = next; position.text = result.text; dialog.localError = "" }
                    else { currentIndex = ["frames", "ndf", "df"].indexOf(dialog.positionMode); dialog.localError = result.error }
                } }
            TextField { id: position; objectName: "annotationPosition"; Layout.fillWidth: true
                Accessible.name: qsTr("标记时间位置"); enabled: dialog.editable }
            Label { text: qsTr("说明（最多 6000 字）") }
            TextArea { id: body; objectName: "annotationBody"; Layout.fillWidth: true; Layout.minimumHeight: 100
                wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; selectByMouse: true
                Accessible.name: qsTr("标记说明"); enabled: dialog.editable }
            CheckBox { id: completed; objectName: "annotationCompleted"; text: qsTr("待办已完成"); Accessible.name: text
                enabled: dialog.editable && kind.currentIndex === 2 }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#FFB4A9"
                text: dialog.stale ? qsTr("作品已变化，请关闭此窗口并重新读取。草稿不会覆盖新内容。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "saveSequenceAnnotation"; text: qsTr("保存"); enabled: dialog.editable
            onClicked: {
                if (dialog.projects.saveEditSequenceAnnotation(dialog.baseline, dialog.annotationId, dialog.values())) { dialog.saved(); dialog.close() }
                else dialog.localError = dialog.projects.errorMessage
            } }
        Button { text: qsTr("取消"); onClicked: dialog.close() }
    }
}
