import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "voiceProfileDialog"
    required property var projects
    property string characterId: ""
    property var baseline: ({})
    property var edited: ({})
    property string localError: ""
    property bool loading: false
    property var selection: (baseline.effective || {}).speechSelection || ({})
    readonly property bool dirty: JSON.stringify(edited) !== JSON.stringify((baseline.effective || {}).settings || {})
    readonly property var fields: [
        { key: "traits", label: qsTr("声音特征"), hint: qsTr("例如：温暖、略带沙哑、年轻感") },
        { key: "pitch", label: qsTr("音高倾向"), hint: qsTr("例如：中低音，避免尖锐") },
        { key: "pace", label: qsTr("语速"), hint: qsTr("例如：偏慢，紧张时加快") },
        { key: "expression", label: qsTr("表达方式"), hint: qsTr("例如：克制、句尾下沉") },
        { key: "emotionRange", label: qsTr("情绪范围"), hint: qsTr("例如：平静到坚定，避免夸张喊叫") },
        { key: "dialogueExample", label: qsTr("对白示例"), hint: qsTr("记录角色典型台词和表演要求") },
        { key: "pronunciation", label: qsTr("发音备注"), hint: qsTr("记录人名、专有词、口音或重音要求") }
    ]
    title: qsTr("角色声音设定")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(720, parent.width - 32)
    height: Math.min(650, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.placeholderText: "#A5A8AE"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label {
        text: dialog.title
        color: "#ECEDEF"
        font.pixelSize: 18
        padding: 12
        background: Rectangle { color: "#27292D" }
    }

    function showCharacter(id) {
        loading = true
        characterId = id
        language.text = "中文"
        scope.currentIndex = 0
        loading = false
        reload()
        if (baseline.projectId) open()
    }
    function reload() {
        if (loading) return
        loading = true
        baseline = projects.voiceProfileSnapshot(characterId, language.text, scope.currentIndex === 1)
        edited = Object.assign({}, (baseline.effective || {}).settings || {})
        localError = baseline.projectId ? "" : qsTr("请选择有效的角色和 1–80 字符的语言。")
        loading = false
    }
    function setField(key, text) {
        if (loading || (edited[key] || "") === text) return
        var next = Object.assign({}, edited)
        next[key] = text
        edited = next
    }
    function apply(restoreInherited) {
        if (projects.saveVoiceProfile(baseline, edited, restoreInherited)) close()
        else localError = projects.errorMessage
    }
    Shortcut { sequence: "Escape"; enabled: dialog.visible; onActivated: dialog.close() }
    onOpened: language.forceActiveFocus(Qt.PopupFocusReason)
    Dialog {
        id: clearConfirmation; objectName: "clearVoiceSelectionConfirmation"; title: qsTr("清除此范围的声音选择？")
        modal: true; parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(480, parent.width - 32); height: Math.min(300, parent.height - 32); standardButtons: Dialog.Ok | Dialog.Cancel
        palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"; palette.base: "#1E2023"
        palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
        background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
        header: Label { text: clearConfirmation.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18 }
        contentItem: Label { wrapMode: Text.Wrap; text: qsTr("保留文字要求和已有音频。后续生成在此范围改用应用默认；仅本集清除会建立无声音选择的本集覆盖。要重新沿用作品选择，请使用“恢复作品级设定”。") }
        onAccepted: {
            if (dialog.projects.clearVoiceSelection(dialog.baseline)) dialog.reload()
            else dialog.localError = dialog.projects.errorMessage
        }
    }
    contentItem: ColumnLayout {
        spacing: 8
        Label {
            text: dialog.baseline.characterName || ""
            textFormat: Text.PlainText
            font.pixelSize: 18
        }
        RowLayout {
            Layout.fillWidth: true
            Label { text: qsTr("语言") }
            TextField {
                id: language
                objectName: "voiceProfileLanguage"
                Accessible.name: qsTr("角色声音语言")
                Layout.fillWidth: true
                placeholderText: qsTr("中文、English 或其他语言")
                selectByMouse: true
                enabled: !dialog.dirty
                onEditingFinished: if (text.trim() !== (dialog.baseline.language || "")) dialog.reload()
            }
            ComboBox {
                id: scope
                objectName: "voiceProfileScope"
                Accessible.name: qsTr("声音设定适用范围")
                model: [qsTr("全作品"), qsTr("仅本集")]
                enabled: !dialog.dirty
                onActivated: dialog.reload()
            }
        }
        Label {
            objectName: "voiceProfileScopeSummary"
            Layout.fillWidth: true
            text: (dialog.baseline.scopeLabel || "") + (dialog.baseline.inherited ? qsTr("；当前沿用作品设定，保存后成为本集覆盖。") : "")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#A5A8AE"
        }
        Label {
            Layout.fillWidth: true
            text: dialog.dirty ? qsTr("有未保存修改。请保存或取消后再切换语言与范围。") : qsTr("记录角色的声音与表演要求。不同语言独立保存，单集覆盖仅作用于当前集。")
            wrapMode: Text.Wrap
            color: "#A5A8AE"
        }
        ScrollView {
            id: form
            objectName: "voiceProfileForm"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                width: form.availableWidth
                Label {
                    objectName: "roleSpeechSelection"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: dialog.selection.voiceId ? qsTr("已选系统声音：%1（%2），语速 %3%4").arg(dialog.selection.voiceName).arg(dialog.selection.voiceLanguage)
                        .arg(dialog.selection.rate).arg(dialog.baseline.inherited ? qsTr("；沿用作品选择") : "")
                        : qsTr("尚未为此范围选择系统声音，生成时使用应用默认。可在对白候选中试听并选择角色声音。")
                }
                Button {
                    objectName: "clearRoleSpeechSelection"; text: qsTr("清除声音选择…"); Accessible.name: text; visible: !!dialog.selection.voiceId
                    enabled: !dialog.dirty && !dialog.baseline.readOnly
                    onClicked: clearConfirmation.open(); onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("以下为文字表演要求，不会自动转成声音参数。可在对白候选的“本句朗读控制”中明确设置音高、强调、停顿与替代读法。") }
                Repeater {
                    model: dialog.fields
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label { text: modelData.label }
                        TextArea {
                            id: fieldEditor
                            objectName: "voiceProfile_" + modelData.key
                            Layout.fillWidth: true
                            Layout.preferredHeight: 70
                            text: dialog.edited[modelData.key] || ""
                            placeholderText: modelData.hint
                            textFormat: TextEdit.PlainText
                            Accessible.name: modelData.label
                            readOnly: !dialog.baseline.projectId || !!dialog.baseline.readOnly
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            padding: 8
                            background: Rectangle {
                                color: "#1E2023"
                                border.color: fieldEditor.activeFocus ? "#C49A57" : "#3A3D42"
                                radius: 4
                            }
                            onTextChanged: dialog.setField(modelData.key, text)
                            onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                            Keys.onTabPressed: event => { nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason); event.accepted = true }
                            Keys.onBacktabPressed: event => { nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason); event.accepted = true }
                        }
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.localError
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#EF9A9A"
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                objectName: "restoreProjectVoiceProfile"
                text: qsTr("恢复作品级设定")
                visible: !!dialog.baseline.episodeId && !!(dialog.baseline.profile || {}).id
                enabled: !dialog.baseline.readOnly
                onClicked: dialog.apply(true)
            }
            Item { Layout.fillWidth: true }
            Button { objectName: "cancelVoiceProfile"; text: qsTr("取消"); onClicked: dialog.close() }
            Button {
                objectName: "saveVoiceProfile"
                text: qsTr("保存设定")
                enabled: !!dialog.baseline.projectId && !dialog.baseline.readOnly
                onClicked: dialog.apply(false)
            }
        }
    }
}
