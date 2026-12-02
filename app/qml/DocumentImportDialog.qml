import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "documentImportDialog"
    required property var importer
    required property var projects
    required property var blockTypes
    property int selectedBlock: 0
    property var currentBlock: ({})
    property bool loadingEditor: false
    property bool reviewFocused: false
    readonly property bool compact: height < 680
    title: qsTr("导入剧本 · 预览与校正")
    modal: true
    focus: true
    closePolicy: Popup.NoAutoClose
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1100, parent.width - 32)
    height: Math.min(740, parent.height - 32)
    palette.window: "#27292D"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.text: "#ECEDEF"
    palette.windowText: "#ECEDEF"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function loadEditor() {
        loadingEditor = true
        currentBlock = importer.reviewModel.block(selectedBlock)
        originalText.text = currentBlock.original || ""
        candidateText.text = currentBlock.text || ""
        typeSelector.currentIndex = Math.max(0, blockTypes.findIndex(item => item.key === currentBlock.type))
        episodeSelector.currentIndex = Math.max(0, importer.episodePlan.findIndex(item => item.id === currentBlock.episodeId))
        includedCheck.checked = currentBlock.included === true
        reviewedCheck.checked = currentBlock.reviewed === true
        loadingEditor = false
    }
    function saveEditor() {
        if (loadingEditor || importer.state !== "review" || selectedBlock < 0)
            return
        if (!importer.reviewModel.edit(selectedBlock, blockTypes[typeSelector.currentIndex].key,
                                      candidateText.text, includedCheck.checked)) {
            editError.text = qsTr("无法更新此段，请检查段落长度和类型。")
        } else {
            editError.text = ""
            reviewedCheck.checked = importer.reviewModel.block(selectedBlock).reviewed === true
        }
    }
    function focusReview() {
        if (!opened || reviewFocused || importer.state !== "review") return
        loadEditor()
        blockList.forceActiveFocus(Qt.PopupFocusReason)
        reviewFocused = true
    }
    function dismiss() {
        // Escape 与“暂存并关闭”一致，保存失败时必须保留窗口和输入。
        if (importer.state === "review") {
            if (importer.suspend()) close()
        } else if (importer.state !== "committing" && importer.cancel()) {
            close()
        }
    }
    onOpened: {
        reviewFocused = false
        selectedBlock = 0
        loadEditor()
        cancelButton.forceActiveFocus(Qt.PopupFocusReason)
        focusReview()
    }
    onSelectedBlockChanged: loadEditor()
    Connections {
        target: dialog.importer
        function onChanged() {
            if (dialog.importer.state === "review" && !dialog.currentBlock.location) dialog.loadEditor()
            dialog.focusReview()
        }
    }

    contentItem: ColumnLayout {
        spacing: 8
        Keys.onEscapePressed: event => { dialog.dismiss(); event.accepted = true }
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: dialog.importer.sourceName + "  →  " + (dialog.importer.target.projectTitle || "")
                      + " / " + (dialog.importer.target.episodeTitle || "")
                elide: Text.ElideMiddle
                Accessible.name: qsTr("导入文件与目标剧集：") + text
            }
            Button {
                visible: dialog.importer.state === "review"
                text: qsTr("打开原件快照对照")
                onClicked: Qt.openUrlExternally(dialog.importer.previewSourceUrl())
            }
        }
        BusyIndicator { running: dialog.importer.state === "reading"; visible: running; Layout.alignment: Qt.AlignHCenter }
        Label { visible: dialog.importer.state === "reading"; text: qsTr("正在读取本地文档，可随时取消。") }
        Label {
            Layout.fillWidth: true
            visible: dialog.importer.errorMessage.length > 0
            text: dialog.importer.errorMessage
            color: "#F0B58A"
            wrapMode: Text.Wrap
        }
        ColumnLayout {
            visible: dialog.importer.state === "review"
            Layout.fillWidth: true
            Layout.fillHeight: true
            RowLayout {
                visible: !dialog.importer.newProject && dialog.importer.episodePlan.length === 1
                Label { text: qsTr("追加到剧集") }
                ComboBox {
                    id: targetSelector
                    objectName: "importTargetSelector"
                    Layout.fillWidth: true
                    model: dialog.projects.episodes
                    textRole: "title"
                    currentIndex: Math.max(0, dialog.projects.episodes.findIndex(item => item.id === dialog.importer.target.episodeId))
                    onActivated: dialog.importer.chooseTarget(model[currentIndex].id)
                    Accessible.name: qsTr("导入目标剧集")
                }
                Button {
                    text: qsTr("重新核对目标")
                    onClicked: dialog.importer.chooseTarget(targetSelector.model[targetSelector.currentIndex].id)
                }
            }
            RowLayout {
                visible: true
                Label {
                    Layout.fillWidth: true
                    text: (dialog.importer.newProject ? qsTr("新建作品 · %1 集待核对") : qsTr("追加导入 · %1 个目标集")).arg(dialog.importer.episodePlan.length)
                }
                Button {
                    id: editPlanButton
                    objectName: "editImportPlan"
                    text: qsTr("作品与分集计划…")
                    onClicked: planDialog.open()
                }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: dialog.compact ? 55 : 105
                clip: true
                TextArea {
                    text: dialog.importer.warnings.join("\n")
                    readOnly: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    Accessible.name: qsTr("转换范围与待校正事项")
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    id: blockList
                    objectName: "importBlockList"
                    Layout.preferredWidth: 235
                    Layout.fillHeight: true
                    clip: true
                    // 草稿暂存/恢复会整体替换模型，不预建屏幕外的旧行委托。
                    cacheBuffer: 0
                    model: dialog.importer.reviewModel
                    currentIndex: dialog.selectedBlock
                    activeFocusOnTab: true
                    keyNavigationEnabled: false
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("待校正段落")
                    Accessible.description: qsTr("上下方向键选择段落，Home 和 End 跳到首尾，Enter 编辑所选段落，Tab 切换操作。")
                    Keys.onPressed: event => {
                        if (event.modifiers !== Qt.NoModifier) return
                        var next = dialog.selectedBlock
                        if (event.key === Qt.Key_Up) --next
                        else if (event.key === Qt.Key_Down) ++next
                        else if (event.key === Qt.Key_Home) next = 0
                        else if (event.key === Qt.Key_End) next = count - 1
                        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            candidateText.forceActiveFocus(Qt.TabFocusReason)
                            event.accepted = true
                            return
                        } else return
                        dialog.selectedBlock = Math.max(0, Math.min(count - 1, next))
                        positionViewAtIndex(dialog.selectedBlock, ListView.Contain)
                        event.accepted = true
                    }
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ItemDelegate {
                        required property var blockData
                        required property int index
                        width: blockList.width
                        highlighted: index === dialog.selectedBlock
                        focusPolicy: Qt.NoFocus
                        text: (blockData.reviewed ? qsTr("已核对 · ") : qsTr("待核对 · ")) + blockData.location
                              + (blockData.included ? "" : qsTr(" · 不采用"))
                        contentItem: Label {
                            text: parent.text
                            color: "#ECEDEF"
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            color: parent.highlighted ? "#3C3429" : parent.hovered ? "#303338" : "#27292D"
                            border.color: blockList.activeFocus && parent.highlighted ? "#A4C8FF"
                                : parent.highlighted ? "#C49A57" : "transparent"
                            border.width: blockList.activeFocus && parent.highlighted ? 2 : 1
                        }
                        onClicked: {
                            dialog.selectedBlock = index
                            dialog.loadEditor()
                            blockList.forceActiveFocus(Qt.MouseFocusReason)
                        }
                        Accessible.role: Accessible.ListItem
                        Accessible.selected: highlighted
                        Accessible.name: text
                        Accessible.onPressAction: clicked()
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ScrollView {
                        visible: (dialog.currentBlock.notice || "").length > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: dialog.compact ? 40 : 55
                        clip: true
                        TextArea {
                            objectName: "importConversionNotice"
                            text: dialog.currentBlock.notice || ""
                            readOnly: true
                            wrapMode: TextEdit.Wrap
                            textFormat: TextEdit.PlainText
                            color: "#F0B58A"
                            Accessible.name: qsTr("当前段落的转换说明")
                        }
                    }
                    Label { text: qsTr("原始提取文字（保留不变）"); font.bold: true }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: dialog.compact ? 45 : 85
                        TextArea {
                            id: originalText
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            textFormat: TextEdit.PlainText
                            background: Rectangle { color: "#1E2023"; border.color: "#3A3D42" }
                            Accessible.name: qsTr("原始提取文字")
                        }
                    }
                    RowLayout {
                        visible: dialog.importer.episodePlan.length > 1
                        Label { text: qsTr("本段归属") }
                        ComboBox {
                            id: episodeSelector
                            objectName: "importEpisodeAssignment"
                            Layout.fillWidth: true
                            model: dialog.importer.episodePlan
                            textRole: "title"
                            onActivated: {
                                dialog.importer.assignEpisode(dialog.selectedBlock, model[currentIndex].id)
                                dialog.loadEditor()
                            }
                            Accessible.name: qsTr("当前段落所属剧集")
                        }
                        Button {
                            text: qsTr("后续段落归入此集")
                            onClicked: {
                                if (episodeSelector.currentIndex >= 0)
                                    dialog.importer.assignEpisode(dialog.selectedBlock,
                                        episodeSelector.model[episodeSelector.currentIndex].id, true)
                                dialog.loadEditor()
                            }
                        }
                    }
                    RowLayout {
                        Label { text: qsTr("校正类型") }
                        ComboBox {
                            id: typeSelector
                            objectName: "importBlockType"
                            model: dialog.blockTypes
                            textRole: "label"
                            Layout.fillWidth: true
                            onActivated: dialog.saveEditor()
                            Accessible.name: qsTr("段落类型")
                        }
                        CheckBox {
                            id: includedCheck
                            objectName: "importBlockIncluded"
                            text: qsTr("采用本段")
                            onClicked: dialog.saveEditor()
                        }
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 60
                        TextArea {
                            id: candidateText
                            objectName: "importCandidateText"
                            // 校正窗口的 Tab 用于遍历操作，不能被文字编辑器吞掉并写入正文。
                            KeyNavigation.priority: KeyNavigation.BeforeItem
                            KeyNavigation.tab: splitButton
                            KeyNavigation.backtab: includedCheck
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            textFormat: TextEdit.PlainText
                            background: Rectangle {
                                color: "#1E2023"
                                border.color: candidateText.activeFocus ? "#A4C8FF" : "#3A3D42"
                                border.width: candidateText.activeFocus ? 2 : 1
                            }
                            onTextChanged: dialog.saveEditor()
                            Accessible.name: qsTr("校正后的段落文字")
                        }
                    }
                    Label { id: editError; color: "#F0B58A"; visible: text.length > 0 }
                    RowLayout {
                        Button {
                            id: splitButton
                            objectName: "splitImportBlock"
                            text: qsTr("在光标处拆分")
                            onClicked: {
                                if (dialog.importer.reviewModel.split(dialog.selectedBlock, candidateText.cursorPosition)) dialog.loadEditor()
                            }
                        }
                        Button {
                            objectName: "mergeImportBlock"
                            text: qsTr("与下一段合并")
                            onClicked: {
                                if (dialog.importer.reviewModel.mergeNext(dialog.selectedBlock)) dialog.loadEditor()
                            }
                        }
                        CheckBox {
                            id: reviewedCheck
                            objectName: "importBlockReviewed"
                            text: qsTr("本段已核对")
                            onClicked: dialog.importer.reviewModel.review(dialog.selectedBlock, checked)
                        }
                    }
                }
            }
            RowLayout {
                Button {
                    id: structureButton
                    objectName: "suggestImportStructure"
                    text: qsTr("识别结构…")
                    onClicked: structureDialog.showSuggestions()
                }
                Button {
                    objectName: "reviewAllImportBlocks"
                    text: qsTr("全部已核对")
                    onClicked: { dialog.importer.reviewModel.reviewAll(); dialog.loadEditor() }
                }
                CheckBox {
                    id: acknowledgement
                    objectName: "importAcknowledgement"
                    text: qsTr("已核对目标和转换提示，同意写入")
                    checked: dialog.importer.acknowledged
                    onClicked: dialog.importer.acknowledged = checked
                }
            }
        }
        Item { visible: dialog.importer.state !== "review"; Layout.fillHeight: true }
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: dialog.importer.draftStatus
                elide: Text.ElideRight
                Accessible.name: text
            }
            Button {
                objectName: "suspendDocumentImport"
                text: qsTr("暂存并关闭（Esc）")
                visible: dialog.importer.state === "review"
                onClicked: { if (dialog.importer.suspend()) dialog.close() }
            }
            Button {
                id: cancelButton
                objectName: "cancelDocumentImport"
                text: dialog.importer.state === "reading" ? qsTr("取消读取") : qsTr("放弃导入")
                onClicked: { if (dialog.importer.cancel()) dialog.close() }
            }
            Button {
                objectName: "confirmDocumentImport"
                text: dialog.importer.newProject ? qsTr("确认创建并保存") : qsTr("确认追加并保存")
                enabled: dialog.importer.canConfirm
                highlighted: true
                onClicked: { if (dialog.importer.confirm()) dialog.close() }
            }
        }
    }
    DocumentImportPlanDialog {
        id: planDialog
        importer: dialog.importer
        onPlanEdited: dialog.loadEditor()
        onClosed: {
            dialog.loadEditor()
            if (dialog.visible) editPlanButton.forceActiveFocus(Qt.PopupFocusReason)
        }
    }
    ImportStructureDialog {
        id: structureDialog
        reviewModel: dialog.importer.reviewModel
        onSuggestionsApplied: { dialog.selectedBlock = 0; dialog.loadEditor() }
        onClosed: if (dialog.visible) structureButton.forceActiveFocus(Qt.PopupFocusReason)
    }
}
