import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: dialog
    objectName: "documentExportDialog"
    required property var exporter
    required property var projects
    property var choices: []
    property var versionIds: ({})
    property bool dirty: true
    readonly property string formatKey: ["pdf", "docx", "fountain", "fdx"][formatSelector.currentIndex]
    readonly property bool running: exporter.state === "rendering"
    readonly property var hostWindow: contentItem.Window.window
    title: qsTr("导出剧本 · 范围与预览")
    modal: true
    focus: true
    closePolicy: Popup.NoAutoClose
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1000, parent.width - 32)
    height: Math.min(760, parent.height - 32)
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function options() {
        return { format: formatKey, template: ["short_drama", "screenplay", "plain"][templateSelector.currentIndex],
            scope: scopeSelector.currentIndex === 0 ? "episode" : "project",
            episodeId: choices.length ? choices[episodeSelector.currentIndex].id : "", versionIds: versionIds,
            author: author.text, edition: edition.text, notes: notes.text,
            includeSettings: settings.checked, includeCharacters: characters.checked,
            includeScenes: scenes.checked, includeNotes: includeNotes.checked,
            includeVersionInfo: versionInfo.checked, includeSceneNumbers: numbers.checked }
    }
    function dismiss() {
        if (running) exporter.cancel()
        close()
    }
    function preparePreview() {
        if (!exporter.prepare(options())) return
        dirty = false
        pages.currentIndex = 1
        previewText.forceActiveFocus(Qt.TabFocusReason)
    }
    function restoreExportFocus() {
        if (!opened) return
        // 保存选择器可能使用独立窗口；关闭后把激活状态和焦点交回可用操作。
        hostWindow.requestActivate()
        forceActiveFocus(Qt.PopupFocusReason)
        var target = running || exporter.state === "completed" ? closeButton
            : exporter.canExport && !dirty ? saveButton : prepareButton
        target.forceActiveFocus(Qt.PopupFocusReason)
    }
    function revealSetting(item) {
        if (!opened || pages.currentIndex !== 0 || !item) return
        var ancestor = item
        while (ancestor && ancestor !== settingsContent) ancestor = ancestor.parent
        if (!ancestor) return
        // Tab 可遍历屏幕外的控件，焦点变化时将对应输入项滚动到可见区域。
        var viewport = settingsScroll.contentItem
        var top = item.mapToItem(settingsContent, 0, 0).y
        var bottom = top + item.height
        var offset = viewport.contentY
        if (top < offset) offset = top
        else if (bottom > offset + viewport.height) offset = bottom - viewport.height
        viewport.contentY = Math.max(0, Math.min(offset, viewport.contentHeight - viewport.height))
    }
    onDirtyChanged: { if (dirty) exporter.acknowledged = false }
    Connections {
        target: dialog.hostWindow
        function onActiveFocusItemChanged() {
            Qt.callLater(dialog.revealSetting, dialog.hostWindow.activeFocusItem)
        }
    }
    onRunningChanged: { if (opened) closeButton.forceActiveFocus(Qt.PopupFocusReason) }
    onOpened: {
        exporter.cancel()
        author.text = ""
        edition.text = ""
        notes.text = ""
        includeNotes.checked = false
        settings.checked = false
        characters.checked = false
        scenes.checked = false
        choices = projects.scriptExportChoices()
        var selected = {}
        for (const item of choices) selected[item.id] = "current"
        versionIds = selected
        episodeSelector.currentIndex = Math.max(0, choices.findIndex(item => item.id === projects.currentEpisodeId))
        dirty = true
        pages.currentIndex = 0
        settingsScroll.contentItem.contentY = 0
        formatSelector.forceActiveFocus(Qt.PopupFocusReason)
    }

    contentItem: ColumnLayout {
        spacing: 8
        Keys.onEscapePressed: event => { dialog.dismiss(); event.accepted = true }
        TabBar {
            Layout.fillWidth: true
            currentIndex: pages.currentIndex
            onCurrentIndexChanged: pages.currentIndex = currentIndex
            TabButton { objectName: "exportSettingsTab"; text: qsTr("交付范围"); enabled: !dialog.running }
            TabButton { objectName: "exportPreviewTab"; text: qsTr("内容预览"); enabled: !dialog.dirty && dialog.exporter.previewText.length > 0 }
        }
        StackLayout {
            id: pages
            Layout.fillWidth: true
            Layout.fillHeight: true
            ScrollView {
                id: settingsScroll
                objectName: "exportSettingsScroll"
                clip: true
                contentWidth: availableWidth
                enabled: !dialog.running
                ColumnLayout {
                    id: settingsContent
                    width: settingsScroll.availableWidth
                    onHeightChanged: {
                        if (dialog.hostWindow) Qt.callLater(dialog.revealSetting, dialog.hostWindow.activeFocusItem)
                    }
                    spacing: 10
                    RowLayout {
                        Label { text: qsTr("输出用途") }
                        ComboBox {
                            id: formatSelector
                            objectName: "exportFormat"
                            Layout.fillWidth: true
                            model: [qsTr("PDF · 阅读与打印"), qsTr("DOCX · 可继续编辑"), qsTr("Fountain · 基础剧本交换"), qsTr("FDX · 基础剧本交换")]
                            onActivated: dialog.dirty = true
                            Accessible.name: qsTr("输出用途与格式")
                        }
                        Label { text: qsTr("模板") }
                        ComboBox {
                            id: templateSelector
                            objectName: "exportTemplate"
                            enabled: dialog.formatKey !== "fountain" && dialog.formatKey !== "fdx"
                            Layout.fillWidth: true
                            model: [qsTr("短剧稿 · 类型标注"), qsTr("影视阅读稿 · 对白缩进"), qsTr("通用结构稿 · 语义标记")]
                            onActivated: dialog.dirty = true
                            Accessible.name: qsTr("剧本模板")
                        }
                    }
                    RowLayout {
                        Label { text: qsTr("导出范围") }
                        ComboBox {
                            id: scopeSelector
                            objectName: "exportScope"
                            model: [qsTr("单集"), qsTr("全剧")]
                            onActivated: dialog.dirty = true
                            Accessible.name: qsTr("导出范围")
                        }
                        ComboBox {
                            id: episodeSelector
                            objectName: "exportEpisode"
                            Layout.fillWidth: true
                            model: dialog.choices
                            textRole: "title"
                            enabled: scopeSelector.currentIndex === 0
                            onActivated: dialog.dirty = true
                            Accessible.name: qsTr("导出剧集")
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("逐集选择稿件与语言，不会自动翻译或替换缺失版本。设定和人物表使用作品当前内容及原有语言。")
                    }
                    Repeater {
                        model: dialog.choices
                        delegate: RowLayout {
                            required property var modelData
                            required property int index
                            visible: scopeSelector.currentIndex === 1 || index === episodeSelector.currentIndex
                            Layout.fillWidth: true
                            Label { text: modelData.title; Layout.preferredWidth: 180; elide: Text.ElideRight }
                            ComboBox {
                                objectName: "exportVersion_" + modelData.id
                                Layout.fillWidth: true
                                model: modelData.versions
                                textRole: "label"
                                currentIndex: 0
                                onActivated: {
                                    var selections = Object.assign({}, dialog.versionIds)
                                    selections[modelData.id] = model[currentIndex].id
                                    dialog.versionIds = selections
                                    dialog.dirty = true
                                }
                                Accessible.name: modelData.title + qsTr("的导出版本")
                            }
                        }
                    }
                    RowLayout {
                        Label { text: qsTr("作者") }
                        TextField {
                            id: author
                            objectName: "exportAuthor"
                            Layout.fillWidth: true
                            placeholderText: qsTr("可留空，仅用于本次导出")
                            selectByMouse: true
                            onTextChanged: dialog.dirty = true
                            Accessible.name: qsTr("本次导出的作者")
                        }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 6
                        CheckBox { id: numbers; text: qsTr("场次编号"); checked: true; onClicked: dialog.dirty = true }
                        CheckBox { id: settings; objectName: "exportSettings"; text: qsTr("创作设定"); onClicked: dialog.dirty = true }
                        CheckBox { id: characters; objectName: "exportCharacters"; text: qsTr("人物表"); onClicked: dialog.dirty = true }
                        CheckBox { id: scenes; objectName: "exportScenes"; text: qsTr("场次表"); onClicked: dialog.dirty = true }
                        CheckBox { id: versionInfo; objectName: "exportVersionInfo"; text: qsTr("版本信息"); checked: true; onClicked: dialog.dirty = true }
                        CheckBox { id: includeNotes; objectName: "exportIncludeNotes"; text: qsTr("交付备注"); onClicked: dialog.dirty = true }
                    }
                    TextField {
                        id: edition
                        objectName: "exportEdition"
                        Layout.fillWidth: true
                        enabled: versionInfo.checked
                        placeholderText: qsTr("本次交付的版本说明（可留空）")
                        selectByMouse: true
                        onTextChanged: dialog.dirty = true
                        Accessible.name: qsTr("本次交付的版本说明")
                    }
                    TextArea {
                        id: notes
                        objectName: "exportNotes"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 85
                        enabled: includeNotes.checked
                        placeholderText: qsTr("仅勾选“交付备注”时导出；此处文字不保存到作品")
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                        textFormat: TextEdit.PlainText
                        onTextChanged: dialog.dirty = true
                        KeyNavigation.priority: KeyNavigation.BeforeItem
                        KeyNavigation.tab: closeButton
                        KeyNavigation.backtab: edition.enabled ? edition : includeNotes
                        Accessible.name: qsTr("本次交付备注，仅勾选时导出")
                    }
                    Label {
                        objectName: "exportFormatNotice"
                        Layout.fillWidth: true
                        text: dialog.formatKey === "fountain"
                            ? qsTr("Fountain 是基于纯文本的剧本交换格式，不固定分页或版式；不能无损转换的内容会列在预览中。分集标题作为大纲节点，部分编辑器不会打印。")
                            : dialog.formatKey === "fdx"
                              ? qsTr("FDX 当前支持基础剧本结构交换；不支持保留的扩展内容会在预览中列出。尚未通过 Final Draft 图形界面往返兼容性验证。")
                              : dialog.formatKey === "docx"
                                ? qsTr("DOCX 是可继续编辑的结构化文档；分页和最终版式可能受文字处理软件影响。")
                                : qsTr("PDF 用于阅读和打印；尚未通过 PDF/UA 或完整屏幕阅读器验收。PDF 与 Fountain/FDX 剧本格式交换用途不同。")
                        wrapMode: Text.Wrap
                    }
                }
            }
            ColumnLayout {
                Label {
                    Layout.fillWidth: true
                    text: qsTr("将包含：") + dialog.exporter.fields.join("；")
                    wrapMode: Text.Wrap
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 56
                    clip: true
                    TextArea {
                        text: dialog.exporter.selections.map(item => item.episodeTitle + "：" + item.label).join("\n")
                        readOnly: true
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        Accessible.name: qsTr("全部导出剧集及所选语言版本")
                    }
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 68
                    clip: true
                    TextArea {
                        objectName: "exportWarnings"
                        text: dialog.exporter.warnings.join("\n")
                        readOnly: true
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        Accessible.name: qsTr("转换说明与输出限制")
                    }
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    TextArea {
                        id: previewText
                        objectName: "exportContentPreview"
                        text: dialog.exporter.previewText
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        background: Rectangle {
                            color: "#1E2023"
                            border.color: previewText.activeFocus ? "#A4C8FF" : "#3A3D42"
                            border.width: previewText.activeFocus ? 2 : 1
                        }
                        Accessible.name: qsTr("实际交付文字预览，分页以生成文件为准")
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: dialog.exporter.errorMessage
            visible: text.length > 0
            color: "#F0B58A"
            wrapMode: Text.Wrap
            Accessible.name: qsTr("导出提示：") + text
        }
        Label {
            Layout.fillWidth: true
            visible: dialog.exporter.state === "completed"
            text: qsTr("已导出：") + dialog.exporter.outputPath
            elide: Text.ElideMiddle
        }
        RowLayout {
            Layout.fillWidth: true
            CheckBox {
                objectName: "exportAcknowledgement"
                text: qsTr("已核对版本、字段与输出限制")
                enabled: !dialog.dirty && !dialog.running
                checked: dialog.exporter.acknowledged && !dialog.dirty
                onClicked: dialog.exporter.acknowledged = checked
            }
            BusyIndicator { visible: dialog.running; running: visible; Layout.preferredHeight: 32; Layout.preferredWidth: 32 }
            Item { Layout.fillWidth: true }
            Button {
                id: closeButton
                objectName: "closeDocumentExport"
                text: dialog.running ? qsTr("取消导出（Esc）") : qsTr("关闭（Esc）")
                onClicked: dialog.dismiss()
            }
            Button {
                id: prepareButton
                objectName: "prepareDocumentExport"
                text: qsTr("生成内容预览")
                enabled: !dialog.running
                onClicked: dialog.preparePreview()
            }
            Button {
                id: saveButton
                objectName: "saveDocumentExport"
                text: qsTr("选择位置并导出")
                highlighted: true
                enabled: dialog.exporter.canExport && !dialog.dirty
                onClicked: outputDialog.open()
            }
        }
        Button {
            Layout.alignment: Qt.AlignRight
            visible: dialog.exporter.state === "completed"
            text: qsTr("打开导出文件")
            onClicked: Qt.openUrlExternally(dialog.exporter.outputUrl)
        }
    }
    FileDialog {
        id: outputDialog
        objectName: "exportFileDialog"
        title: qsTr("保存剧本（请选择新文件名）")
        fileMode: FileDialog.SaveFile
        nameFilters: dialog.formatKey === "pdf" ? [qsTr("PDF 阅读稿 (*.pdf)")]
            : dialog.formatKey === "docx" ? [qsTr("DOCX 可编辑稿 (*.docx)")]
            : dialog.formatKey === "fdx" ? [qsTr("FDX 交换稿 (*.fdx)")] : [qsTr("Fountain 交换稿 (*.fountain)")]
        defaultSuffix: dialog.formatKey
        onAccepted: {
            if (!dialog.dirty) dialog.exporter.exportTo(selectedFile)
            Qt.callLater(dialog.restoreExportFocus)
        }
        onRejected: Qt.callLater(dialog.restoreExportFocus)
    }
}
