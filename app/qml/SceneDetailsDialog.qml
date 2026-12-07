import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "sceneDetailsDialog"
    required property var projects
    property var baseline: ({})
    property var edited: ({})
    property var selectedBibleIds: []
    property string localError: ""
    property var extraction: ({})
    readonly property var settings: [
        { key: "", label: qsTr("待决定") }, { key: "interior", label: qsTr("内景") },
        { key: "exterior", label: qsTr("外景") }, { key: "mixed", label: qsTr("内外景结合") }
    ]
    readonly property var fields: [
        { key: "location", label: qsTr("地点"), hint: qsTr("例如：旧钟楼二层"), height: 52 },
        { key: "timeOfDay", label: qsTr("时间"), hint: qsTr("例如：第二天清晨，雨后"), height: 52 },
        { key: "characters", label: qsTr("出场角色"), hint: qsTr("用文字记录出场人物，可分行填写"), height: 70 },
        { key: "props", label: qsTr("道具"), hint: qsTr("例如：怀表、湿透的信封"), height: 70 },
        { key: "actionSummary", label: qsTr("动作摘要"), hint: qsTr("本场发生了什么，人物做了什么"), height: 90 },
        { key: "emotionalGoal", label: qsTr("情绪目标"), hint: qsTr("希望传达什么情绪或情绪变化"), height: 70 },
        { key: "visualToneException", label: qsTr("本场视觉基调例外"),
          hint: qsTr("留空沿用作品基调。例如：本场是回忆片段，改用黑白二维线稿。"), height: 90 }
    ]
    title: qsTr("场次信息")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(700, parent.width - 32)
    height: Math.min(560, parent.height - 32)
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

    function showScene(sceneId) {
        var snapshot = projects.sceneDetailsSnapshot(sceneId)
        if (!snapshot.scene) return
        baseline = JSON.parse(JSON.stringify(snapshot))
        edited = Object.assign({}, baseline.scene.breakdown)
        selectedBibleIds = (baseline.scene.bibleItemIds || []).slice()
        extraction = ({})
        references.reset()
        localError = ""
        tabs.currentIndex = 0
        open()
    }
    function setField(key, value) {
        if ((edited[key] || "") === value) return
        var next = Object.assign({}, edited)
        next[key] = value
        edited = next
        localError = ""
    }
    function apply() {
        if (projects.updateSceneDetails(baseline, edited, selectedBibleIds)) close()
        else localError = projects.errorMessage
    }
    function neighborText(scene) {
        return scene && scene.id ? qsTr("场次 %1：%2").arg(scene.sortOrder + 1).arg(scene.title || qsTr("未命名")) : qsTr("无")
    }
    function reveal(item) {
        var viewport = formScroll.contentItem
        var position = item.mapToItem(viewport.contentItem, 0, 0)
        if (position.y < viewport.contentY) viewport.contentY = Math.max(0, position.y - 8)
        else if (position.y + item.height > viewport.contentY + viewport.height)
            viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height,
                                                    position.y + item.height - viewport.height + 8))
    }
    onOpened: setting.forceActiveFocus(Qt.PopupFocusReason)
    onClosed: { baseline = ({}); edited = ({}); selectedBibleIds = []; localError = "" }
    Shortcut { sequence: "Escape"; enabled: dialog.visible; onActivated: dialog.close() }
    contentItem: ColumnLayout {
        spacing: 8
        Label {
            Layout.fillWidth: true
            text: dialog.baseline.scene ? qsTr("%1 · 场次 %2：%3").arg(dialog.baseline.episodeTitle)
                  .arg(dialog.baseline.scene.sortOrder + 1).arg(dialog.baseline.scene.title || qsTr("未命名")) : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("前场：%1\n后场：%2").arg(dialog.neighborText(dialog.baseline.previousScene))
                  .arg(dialog.neighborText(dialog.baseline.nextScene))
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: "#A5A8AE"
        }
        TabBar {
            id: tabs
            Layout.fillWidth: true
            TabButton { objectName: "sceneDetailsEditTab"; text: qsTr("编辑信息") }
            TabButton {
                objectName: "sceneDetailsScriptTab"
                text: qsTr("关联剧本（%1）").arg((dialog.baseline.scriptBlocks || []).length)
            }
            TabButton {
                objectName: "sceneDetailsBibleTab"
                text: qsTr("关联设定（%1）").arg(dialog.selectedBibleIds.length)
            }
            TabButton { objectName: "sceneExtractionTab"; text: qsTr("重新抽取") }
        }
        Label {
            Layout.fillWidth: true
            text: tabs.currentIndex === 0 ? qsTr("一般信息可留空待决定；视觉基调例外留空则沿用作品基调。手写说明与关联设定分别保留，应用后保存。")
                  : tabs.currentIndex === 1 ? qsTr("按当前段落的场次关联显示。需要修改正文或关联时，请返回剧本编辑区。")
                  : tabs.currentIndex === 2 ? qsTr("选择本场引用的角色、地点或道具。应用后保存关联，手写说明保持原文。设定变化会提示相关内容复核。")
                  : qsTr("从关联剧本整理候选，逐项采用到窗口草稿；现有信息不会自动替换。")
            wrapMode: Text.Wrap
            color: "#A5A8AE"
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex
            ScrollView {
                id: formScroll
                objectName: "sceneDetailsForm"
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: formScroll.availableWidth
                    spacing: 7
                    Label {
                        objectName: "sceneVisualToneSummary"
                        Layout.fillWidth: true
                        text: {
                            const tones = dialog.projects.bibleItems.filter(item =>
                                item.itemType === "visual_tone" && item.referenced)
                            return tones.length > 0
                                ? qsTr("本集关联的作品视觉基调：%1").arg(tones.map(item =>
                                    item.name + (item.description ? "：" + item.description : "")).join("；"))
                                : qsTr("本集尚未关联作品视觉基调，可在创作圣经中设置。场次例外仅适用于本场。")
                        }
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: "#A5A8AE"
                    }
                    Label { text: qsTr("内外景") }
                    ComboBox {
                        id: setting
                        objectName: "sceneDetailsSetting"
                        Layout.fillWidth: true
                        Accessible.name: qsTr("内外景")
                        model: dialog.settings
                        textRole: "label"
                        currentIndex: Math.max(0, dialog.settings.findIndex(item => item.key === (dialog.edited.setting || "")))
                        onActivated: dialog.setField("setting", dialog.settings[currentIndex].key)
                        onActiveFocusChanged: if (activeFocus) dialog.reveal(this)
                    }
                    Repeater {
                        model: dialog.fields
                        delegate: ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Label { text: modelData.label }
                            TextArea {
                                id: fieldEditor
                                objectName: "sceneDetails_" + modelData.key
                                Layout.fillWidth: true
                                Layout.preferredHeight: modelData.height
                                text: dialog.edited[modelData.key] || ""
                                textFormat: TextEdit.PlainText
                                placeholderText: modelData.hint
                                Accessible.name: modelData.label
                                wrapMode: TextEdit.Wrap
                                selectByMouse: true
                                padding: 8
                                background: Rectangle {
                                    color: "#1E2023"
                                    border.color: fieldEditor.activeFocus ? "#C49A57" : "#3A3D42"
                                    radius: 4
                                }
                                onTextChanged: dialog.setField(modelData.key, text)
                                KeyNavigation.priority: KeyNavigation.BeforeItem
                                Keys.onTabPressed: event => { nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason); event.accepted = true }
                                Keys.onBacktabPressed: event => { nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason); event.accepted = true }
                                onActiveFocusChanged: if (activeFocus) dialog.reveal(this)
                            }
                        }
                    }
                }
            }
            ScrollView {
                clip: true
                TextArea {
                    objectName: "sceneDetailsScript"
                    text: (dialog.baseline.scriptBlocks || []).map((block, index) => (index + 1) + ". " + block.text).join("\n\n")
                    placeholderText: qsTr("本场尚未关联剧本段落。")
                    textFormat: TextEdit.PlainText
                    Accessible.name: qsTr("本场关联剧本，只读")
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    KeyNavigation.priority: KeyNavigation.BeforeItem
                    KeyNavigation.tab: applyButton
                    KeyNavigation.backtab: tabs
                }
            }
            SceneBibleReferences {
                id: references
                choices: dialog.baseline.bibleChoices || []
                selectedIds: dialog.selectedBibleIds
                onSelectionChanged: ids => { dialog.selectedBibleIds = ids; dialog.localError = "" }
            }
            ScrollView {
                id: extractionScroll
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: extractionScroll.availableWidth
                    Button {
                        objectName: "extractSceneFields"
                        text: qsTr("提取候选信息")
                        onClicked: {
                            dialog.extraction = dialog.projects.sceneExtractionSuggestions(dialog.baseline)
                            dialog.localError = dialog.projects.errorMessage
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: (dialog.extraction.warnings || []).join("\n")
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                    Repeater {
                        model: [{key: "setting", label: qsTr("内外景")}].concat(
                            dialog.fields.filter(field => field.key !== "visualToneException"))
                        delegate: ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: modelData.label + "：" + ((dialog.extraction.values || {})[modelData.key] || qsTr("未能判定，需人工填写"))
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                            }
                            Button {
                                objectName: "adoptSceneField_" + modelData.key
                                text: qsTr("采用此项候选")
                                enabled: !!(dialog.extraction.values || {})[modelData.key]
                                onClicked: dialog.setField(modelData.key, dialog.extraction.values[modelData.key])
                                onActiveFocusChanged: if (activeFocus) {
                                    let view = extractionScroll.contentItem
                                    let point = mapToItem(view.contentItem, 0, 0)
                                    view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, point.y - 48))
                                }
                            }
                        }
                    }
                    Label { text: qsTr("抽取依据（原文）") }
                    TextArea {
                        Layout.fillWidth: true
                        text: dialog.extraction.evidence || ""
                        textFormat: TextEdit.PlainText
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                    }
                }
            }
        }
        Label {
            objectName: "sceneDetailsError"
            Layout.fillWidth: true
            visible: dialog.localError !== ""
            text: dialog.localError
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#EE9A9A"
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            Button { objectName: "cancelSceneDetails"; text: qsTr("取消"); onClicked: dialog.close() }
            Button {
                id: applyButton
                objectName: "applySceneDetails"
                text: qsTr("应用到场次")
                highlighted: true
                onClicked: dialog.apply()
            }
        }
    }
}
