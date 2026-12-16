import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "dialogueEditorDialog"
    required property var projects
    property var baseline: ({})
    property var delivery: ({})
    property string localError: ""
    property bool loading: false
    property var speakers: []
    readonly property var line: baseline.line || ({})
    readonly property var translationSettings: ({
        purpose: ["literal", "natural", "localized", "length_limited"][translationPurpose.currentIndex] || "natural",
        characterLimit: translationLimit.value,
        targetDurationMilliseconds: translationDuration.value
    })
    readonly property var translationFit: !loading && line.originalLineId
        ? projects.dialogueTranslationFit(baseline, textEditor.text, translationSettings) : ({})
    readonly property string voiceSummary: {
        // 显式订阅设定列表，使其他窗口保存声音后对照内容也会更新。
        const profiles = projects.voiceProfiles
        const actor = speakers[speaker.currentIndex]
        if (!actor || !actor.id) return ""
        const snapshot = projects.voiceProfileSnapshot(actor.id, language.text, true)
        const voice = (snapshot.effective || {}).settings || {}
        if (!(snapshot.effective || {}).id) return qsTr("此角色在该语言下尚无声音设定。")
        var parts = [snapshot.inherited ? qsTr("声音参考：沿用作品级设定") : qsTr("声音参考：本集覆盖")]
        const labels = [
            ["traits", qsTr("声音特征")], ["pitch", qsTr("音高倾向")], ["pace", qsTr("语速")],
            ["expression", qsTr("表达方式")], ["emotionRange", qsTr("情绪范围")],
            ["dialogueExample", qsTr("对白示例")], ["pronunciation", qsTr("发音备注")]
        ]
        for (const field of labels) if (voice[field[0]]) parts.push(field[1] + "：" + voice[field[0]])
        return parts.join("\n")
    }
    readonly property var glossaryMatches: {
        const items = projects.bibleItems
        const dialogueLines = projects.dialogueLines
        const original = dialogueLines.find(item => item.id === line.originalLineId)
        const sourceText = line.originalText || line.text || ""
        const sourceLanguage = original ? (original.language || "").trim().toLocaleLowerCase() : ""
        const targetLanguage = language.text.trim().toLocaleLowerCase()
        if (!line.originalLineId || !sourceText || !sourceLanguage || !targetLanguage) return []
        return items.filter(function(item) {
            const details = item.details || ({})
            return item.itemType === "localization_term" && item.name && details.translatedTerm
                && details.sourceLanguage && details.sourceLanguage.trim().toLocaleLowerCase() === sourceLanguage
                && details.targetLanguage && details.targetLanguage.trim().toLocaleLowerCase() === targetLanguage
                && sourceText.includes(item.name)
        }).map(function(item) {
            return {source: item.name, target: item.details.translatedTerm, tone: item.details.tone || ""}
        })
    }
    readonly property var fields: [
        { key: "tone", label: qsTr("语气") }, { key: "emotion", label: qsTr("情绪") },
        { key: "pauses", label: qsTr("停顿") }, { key: "emphasis", label: qsTr("强调") },
        { key: "pronunciation", label: qsTr("发音备注") }, { key: "pace", label: qsTr("语速") }
    ]
    title: line.id ? qsTr("编辑对白") : line.originalLineId ? qsTr("添加译文") : qsTr("添加对白")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(780, parent.width - 32)
    height: Math.min(720, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; color: "#ECEDEF"; padding: 12; font.pixelSize: 18; background: Rectangle { color: "#27292D" } }
    function showSnapshot(snapshot, targetLanguage, settings) {
        if (!snapshot.projectId) return
        loading = true
        baseline = snapshot
        delivery = Object.assign({}, line.delivery || {})
        language.text = targetLanguage || line.language || ""
        var translation = settings || line.translationSettings || ({})
        translationPurpose.currentIndex = Math.max(0, ["literal", "natural", "localized", "length_limited"].indexOf(translation.purpose || "natural"))
        translationLimit.value = translation.characterLimit || 80
        translationDuration.value = translation.targetDurationMilliseconds || 0
        textEditor.text = line.text || ""
        localError = ""
        acknowledge.checked = false
        var choices = [{ kind: "unassigned", id: "", label: qsTr("待指定说话人") }, { kind: "narration", id: "", label: qsTr("旁白") }]
        for (var item of projects.bibleItems) if (item.itemType === "character") choices.push({ kind: "character", id: item.id, label: item.name })
        if (line.characterMissing) choices.push({ kind: "character", id: line.characterId, label: qsTr("原角色已删除，待重新指定") })
        speakers = choices
        speaker.currentIndex = Math.max(0, choices.findIndex(item => item.kind === line.speakerKind && item.id === line.characterId))
        loading = false
        open()
    }
    function save() {
        var actor = speakers[speaker.currentIndex]
        var values = { text: textEditor.text, language: language.text, speakerKind: actor.kind, characterId: actor.id, delivery: delivery }
        if (line.originalLineId) values.translationSettings = translationSettings
        if (projects.saveDialogueLine(baseline, values, acknowledge.checked)) close()
        else localError = projects.errorMessage
    }
    Shortcut { sequence: "Escape"; enabled: dialog.visible; onActivated: dialog.close() }
    onOpened: language.forceActiveFocus(Qt.PopupFocusReason)
    contentItem: ColumnLayout {
        ScrollView {
            id: form
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                width: form.availableWidth
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("语言") }
                    TextField { id: language; objectName: "dialogueLanguage"; Accessible.name: qsTr("对白语言"); Layout.fillWidth: true; selectByMouse: true; placeholderText: qsTr("中文、English 或其他语言") }
                    ComboBox { id: speaker; objectName: "dialogueSpeaker"; Accessible.name: qsTr("对白说话人"); model: dialog.speakers; textRole: "label"; Layout.preferredWidth: 220 }
                }
                Label {
                    Layout.fillWidth: true
                    text: dialog.line.sourceStatus === "changed" ? qsTr("剧本来源已变化；原台词保留，请对照复核。")
                        : dialog.line.sourceStatus === "missing" ? qsTr("原剧本段落或版本已不存在；旧来源和对白仍保留。")
                        : dialog.line.sourceStatus === "manual" ? qsTr("手工台词，未关联剧本段落。") : qsTr("对白已关联剧本来源，编辑不会改动原剧本。")
                    wrapMode: Text.Wrap
                    color: "#D8B575"
                }
                Label {
                    Layout.fillWidth: true
                    visible: !!dialog.line.sourceBlockId
                    text: qsTr("保存时的剧本来源：\n") + (dialog.line.sourceText || "")
                    textFormat: Text.PlainText; wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: dialog.line.sourceStatus === "changed"
                    text: qsTr("当前剧本来源：\n") + ((dialog.line.currentSource || {}).text || "")
                    textFormat: Text.PlainText; wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: !!dialog.line.originalLineId
                    text: qsTr("原句：\n") + (dialog.line.originalText || "")
                        + (dialog.line.translationStale ? qsTr("\n原句已更新，请复核译文：\n") + (dialog.line.currentOriginalText || "") : "")
                    textFormat: Text.PlainText; wrapMode: Text.Wrap
                }
                Label { text: qsTr("表演台词") }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: !!dialog.line.originalLineId
                    Label { text: qsTr("翻译目的") }
                    ComboBox {
                        id: translationPurpose
                        objectName: "translationPurpose"
                        Accessible.name: qsTr("翻译目的")
                        Layout.fillWidth: true
                        model: [qsTr("直译"), qsTr("自然口语"), qsTr("本地化表达"), qsTr("字数受限")]
                    }
                    Label { text: qsTr("字符上限（按可见字符计数）") }
                    SpinBox {
                        id: translationLimit
                        objectName: "translationCharacterLimit"
                        Accessible.name: qsTr("译文字符上限")
                        from: 1; to: 100000; value: 80; editable: true
                        Layout.fillWidth: true
                    }
                    Label { Layout.fillWidth: true; text: qsTr("目标时长（毫秒；0 表示参考原句已采用录音）"); wrapMode: Text.Wrap }
                    SpinBox {
                        id: translationDuration
                        objectName: "translationTargetDuration"
                        Accessible.name: qsTr("译文目标时长，毫秒")
                        from: 0; to: 86400000; editable: true
                        Layout.fillWidth: true
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: dialog.glossaryMatches.length > 0
                    text: qsTr("词汇表建议（可选采用；不会自动改写译文）")
                    color: "#D8B575"
                }
                Repeater {
                    model: dialog.glossaryMatches
                    delegate: Button {
                        required property var modelData
                        objectName: "applyGlossary_" + modelData.source
                        Layout.fillWidth: true
                        text: modelData.source + " → " + modelData.target
                            + (modelData.tone ? " · " + modelData.tone : "")
                        Accessible.name: qsTr("采用词汇表译名：%1 → %2").arg(modelData.source).arg(modelData.target)
                        onClicked: {
                            var start = textEditor.selectionStart
                            var end = textEditor.selectionEnd
                            if (start !== end) {
                                textEditor.remove(start, end)
                                textEditor.insert(start, modelData.target)
                            } else {
                                var current = textEditor.text
                                var before = start > 0 && !/\s$/.test(current.slice(0, start)) ? " " : ""
                                var after = start < current.length && !/^\s/.test(current.slice(start)) ? " " : ""
                                textEditor.insert(start, before + modelData.target + after)
                            }
                        }
                    }
                }
                TextArea {
                    id: textEditor
                    objectName: "dialogueText"
                    Accessible.name: qsTr("表演台词")
                    Layout.fillWidth: true
                    Layout.preferredHeight: 130
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    selectByMouse: true
                    padding: 8
                    background: Rectangle { color: "#1E2023"; border.color: textEditor.activeFocus ? "#C49A57" : "#3A3D42"; radius: 4 }
                    onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                    Keys.onTabPressed: event => { nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason); event.accepted = true }
                    Keys.onBacktabPressed: event => { nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason); event.accepted = true }
                }
                Label {
                    objectName: "translationFitMessage"
                    Layout.fillWidth: true
                    visible: !!dialog.line.originalLineId
                    text: dialog.translationFit.message || ""
                    textFormat: Text.PlainText; wrapMode: Text.Wrap
                    color: "#D8B575"
                }
                Button {
                    objectName: "locateTranslationOverflow"
                    visible: !!dialog.line.originalLineId && dialog.translationFit.overflowUtf16Index >= 0
                    text: qsTr("定位超出字符")
                    onClicked: {
                        textEditor.forceActiveFocus(Qt.OtherFocusReason)
                        textEditor.select(dialog.translationFit.overflowUtf16Index, textEditor.length)
                        FocusNavigation.reveal(textEditor)
                    }
                }
                Label {
                    objectName: "dialogueVoiceReference"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: dialog.voiceSummary
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: "#A5A8AE"
                }
                Repeater {
                    model: dialog.fields
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label { text: modelData.label }
                        TextField {
                            objectName: "dialogue_" + modelData.key
                            Accessible.name: modelData.label
                            Layout.fillWidth: true
                            text: dialog.delivery[modelData.key] || ""
                            selectByMouse: true
                            onTextEdited: {
                                var next = Object.assign({}, dialog.delivery)
                                next[modelData.key] = text
                                dialog.delivery = next
                            }
                            onActiveFocusChanged: if (activeFocus) FocusNavigation.reveal(this)
                        }
                    }
                }
                CheckBox {
                    id: acknowledge
                    objectName: "acknowledgeDialogueSource"
                    visible: dialog.line.sourceStatus === "changed" || !!dialog.line.translationStale
                    enabled: dialog.line.sourceStatus !== "missing"
                    text: qsTr("已对照当前来源复核，保存时更新来源快照")
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("这里只保存台词与表演要求；音频候选将在声音工作流中独立管理。")
                    color: "#A5A8AE"; wrapMode: Text.Wrap
                }
            }
        }
        Label { Layout.fillWidth: true; visible: text.length > 0; text: dialog.localError; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#EF9A9A" }
        RowLayout {
            Item { Layout.fillWidth: true }
            Button { text: qsTr("取消"); onClicked: dialog.close() }
            Button { objectName: "saveDialogueLine"; text: qsTr("保存对白"); onClicked: dialog.save() }
        }
    }
}
