import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "speechPlanDialog"
    required property var projects
    property var baseline: ({})
    property string sourceText: ""
    property string sourceLanguage: ""
    property string localError: ""
    readonly property bool stale: sourceText !== (baseline.line || {}).text || sourceLanguage.toLowerCase() !== String((baseline.line || {}).language || "").toLowerCase()
    signal saved()
    title: qsTr("本句朗读控制")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(820, parent.width - 32); height: Math.min(820, parent.height - 32); closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"; palette.base: "#1E2023"
    palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"; palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    ListModel { id: segments }
    function load(plan) {
        sourceText = plan.sourceText; sourceLanguage = plan.sourceLanguage
        pitch.value = plan.pitch; before.value = plan.pauseBeforeMs
        segments.clear()
        for (var part of plan.segments) segments.append(part)
    }
    function showLine(lineId) {
        baseline = projects.dialogueSpeechPlanSnapshot(lineId); localError = ""
        if (!baseline.plan) return
        load(baseline.plan); open()
    }
    function rebuild() {
        load({ sourceText: baseline.line.text, sourceLanguage: baseline.line.language, pitch: 0, pauseBeforeMs: 0,
            segments: [{text: baseline.line.text, spokenText: "", emphasis: false, pauseAfterMs: 0}] })
        localError = ""
    }
    function plan() {
        var parts = []
        for (var i = 0; i < segments.count; ++i) {
            var part = segments.get(i)
            parts.push({text: part.text, spokenText: part.spokenText, emphasis: part.emphasis, pauseAfterMs: part.pauseAfterMs})
        }
        return {sourceText: sourceText, sourceLanguage: sourceLanguage, pitch: pitch.value, pauseBeforeMs: before.value, segments: parts}
    }
    function split(index, position) {
        var part = segments.get(index), text = part.text
        if (segments.count >= 32 || part.spokenText || position <= 0 || position >= text.length) return
        var character = text.charCodeAt(position)
        if (character >= 0xDC00 && character <= 0xDFFF) { localError = qsTr("请把光标移到完整字符之间。"); return }
        var rest = {text: text.slice(position), spokenText: "", emphasis: part.emphasis, pauseAfterMs: part.pauseAfterMs}
        segments.setProperty(index, "text", text.slice(0, position)); segments.setProperty(index, "pauseAfterMs", 0)
        segments.insert(index + 1, rest); localError = ""
    }
    function save(clear) {
        if (projects.saveDialogueSpeechPlan(baseline, clear ? ({}) : plan())) { saved(); close() }
        else localError = projects.errorMessage
    }
    contentItem: ColumnLayout {
        ScrollView {
            id: scroll; objectName: "speechPlanScroll"; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 10
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("控制当前这一句的实际朗读。中文/英文系统声音支持音高、片段强调和显式停顿；替代读法可填写同音文字或缩写展开，只改变朗读，不修改剧本和字幕。情绪、音色及读音效果仍需试听。") }
                Label { objectName: "speechPlanStale"; visible: dialog.stale; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#EF9A9A"; text: qsTr("台词或语言已变化。下面保留旧控制供对照，请按当前台词重建并核对，或清除旧控制后使用普通朗读。") }
                TextArea { visible: dialog.stale; Layout.fillWidth: true; text: (dialog.baseline.line || {}).text || ""; readOnly: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; Accessible.name: qsTr("变化后的当前台词"); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                Button { objectName: "rebuildSpeechPlan"; text: qsTr("按当前台词重建，清除窗口内控制"); Accessible.name: text; onClicked: dialog.rebuild(); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                Flow {
                    Layout.fillWidth: true; spacing: 10
                    RowLayout {
                        Label { text: qsTr("全句音高") }
                        SpinBox { id: pitch; objectName: "speechPlanPitch"; from: -10; to: 10; focusPolicy: Qt.StrongFocus; Accessible.name: qsTr("全句音高，负十至十"); enabled: !dialog.stale; onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                    }
                    RowLayout {
                        Label { text: qsTr("句前停顿（毫秒）") }
                        SpinBox { id: before; objectName: "speechPlanBefore"; from: 0; to: 5000; stepSize: 100; editable: true; focusPolicy: Qt.StrongFocus; Accessible.name: qsTr("句前停顿毫秒"); enabled: !dialog.stale; onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                    }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("在片段原文中放置光标，可拆成两段以分别强调或添加停顿。最多 32 段，原文和实际朗读总长各不超过 2000 字符，总停顿不超过 30 秒。替代读法不是音标，留空表示朗读原文。") }
                Repeater {
                    model: segments
                    delegate: Frame {
                        id: row; required property int index; required property string text; required property string spokenText; required property bool emphasis; required property int pauseAfterMs
                        Layout.fillWidth: true; enabled: !dialog.stale
                        background: Rectangle { color: "#222428"; border.color: "#3A3D42"; radius: 5 }
                        ColumnLayout {
                            anchors.fill: parent
                            Label { text: qsTr("片段 %1 原文").arg(row.index + 1) }
                            TextArea {
                                id: original; objectName: "speechSegmentText_" + row.index; Layout.fillWidth: true; text: row.text; readOnly: true; selectByMouse: true
                                wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; Accessible.name: qsTr("片段 %1 原文，光标决定拆分位置").arg(row.index + 1)
                                onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                            }
                            Button { objectName: "splitSpeechSegment_" + row.index; text: qsTr("在光标处拆分"); Accessible.name: qsTr("拆分片段 %1").arg(row.index + 1); enabled: segments.count < 32 && !row.spokenText && original.cursorPosition > 0 && original.cursorPosition < row.text.length; onClicked: dialog.split(row.index, original.cursorPosition); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                            TextField {
                                objectName: "speechSegmentAlias_" + row.index; Layout.fillWidth: true; text: row.spokenText; maximumLength: 2000
                                placeholderText: qsTr("替代读法（可选），例如将缩写写成完整名称"); Accessible.name: qsTr("片段 %1 替代读法").arg(row.index + 1)
                                onTextEdited: segments.setProperty(row.index, "spokenText", text)
                                onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                            }
                            Flow {
                                Layout.fillWidth: true; spacing: 8
                                CheckBox { objectName: "speechSegmentEmphasis_" + row.index; text: qsTr("强调此片段"); checked: row.emphasis; focusPolicy: Qt.StrongFocus; Accessible.name: qsTr("强调片段 %1").arg(row.index + 1); onToggled: segments.setProperty(row.index, "emphasis", checked); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                                RowLayout {
                                    Label { text: qsTr("段后停顿（毫秒）") }
                                    SpinBox { objectName: "speechSegmentPause_" + row.index; from: 0; to: 5000; stepSize: 100; editable: true; value: row.pauseAfterMs; focusPolicy: Qt.StrongFocus; Accessible.name: qsTr("片段 %1 后停顿毫秒").arg(row.index + 1); onValueModified: segments.setProperty(row.index, "pauseAfterMs", value); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this) }
                                }
                            }
                        }
                    }
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#EF9A9A"; text: dialog.localError; visible: !!text; Accessible.name: text }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("保存后用于本句的单次或批量生成。已有音频只提示复核，不重做；生成预览仍需单独确认保留。") }
        Flow {
            Layout.fillWidth: true; spacing: 8
            Button { objectName: "clearSpeechPlan"; text: qsTr("清除此句控制，恢复普通朗读"); enabled: !!(dialog.baseline.line || {}).speechPlan; onClicked: dialog.save(true) }
            Button { objectName: "cancelSpeechPlan"; text: qsTr("取消"); onClicked: dialog.close() }
            Button { objectName: "saveSpeechPlan"; text: qsTr("确认保存朗读控制"); enabled: !!dialog.baseline.plan && !dialog.stale; onClicked: dialog.save(false) }
        }
    }
}
