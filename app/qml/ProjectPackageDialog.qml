import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

Dialog {
    id: dialog
    objectName: "packageContentsDialog"
    required property var projects
    property url destination
    readonly property var preview: projects.projectPackagePreview
    readonly property bool hasPreview: !!preview.targetPath
    readonly property bool inspecting: projects.packagePreviewBusy
    readonly property bool running: inspecting || projects.packageCreateBusy
    property string operation: "preview"
    readonly property var task: operation === "preview" ? projects.packagePreviewStatus : projects.packageCreateStatus
    property bool submitted: false
    property var packageLanguages: []
    property var languageSelections: ({})
    property var packageSequences: []
    property var sequenceSelections: ({})
    readonly property var hostWindow: contentItem.Window.window
    title: inspecting ? qsTr("正在检查资料包范围") : running ? qsTr("正在创建资料包")
        : hasPreview ? qsTr("确认资料包范围") : qsTr("选择资料包内容")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(860, parent.width - 32)
    height: Math.min(700, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function options() {
        var selectedLanguages = []
        var selectedVersions = []
        for (var v = 0; v < packageSequences.length; ++v)
            if (sequenceSelections[packageSequences[v].versionId] !== false)
                selectedVersions.push(packageSequences[v].versionId)
        for (var i = 0; i < packageLanguages.length; ++i) {
            var language = packageLanguages[i]
            if (languageSelections[language] !== false) selectedLanguages.push(language)
        }
        return { storyAndScript: story.checked, creativeBible: bible.checked,
            storyboard: storyboard.checked, visualReferences: references.checked,
            versions: versions.checked && story.checked, media: media.checked,
            subtitles: subtitles.checked, sounds: sounds.checked, notes: notes.checked,
            sourceReport: sourceReport.checked, rightsReport: rightsReport.checked, checkReport: checkReport.checked,
            editSequences: sequences.checked, restrictSequenceVersions: selectedVersions.length !== packageSequences.length, sequenceVersionIds: selectedVersions,
            restrictLanguages: !allLanguages.checked, languages: allLanguages.checked ? [] : selectedLanguages }
    }
    function invalidate() {
        if (acknowledged) acknowledged.checked = false
        if (projects) projects.cancelProjectPackagePreview()
    }
    function prepare() {
        if (running) return
        operation = "preview"
        acknowledged.checked = false
        if (!projects.startProjectPackagePreview(destination, options()))
            story.forceActiveFocus(Qt.TabFocusReason)
    }
    function dismiss() {
        if (inspecting) invalidate()
        else if (running) projects.cancelProjectPackage()
        else close()
    }
    function restoreFocus() {
        if (!opened) return
        hostWindow.requestActivate()
        if (running) cancelButton.forceActiveFocus(Qt.PopupFocusReason)
        else if (hasPreview) previewText.forceActiveFocus(Qt.PopupFocusReason)
        else chooseFolder.forceActiveFocus(Qt.PopupFocusReason)
    }
    onPreviewChanged: acknowledged.checked = false
    onDestinationChanged: invalidate()
    onOpened: {
        if (running) {
            operation = inspecting ? "preview" : "create"
            cancelButton.forceActiveFocus(Qt.PopupFocusReason)
            return
        }
        submitted = false
        invalidate()
        projects.clearError()
        packageLanguages = projects.projectPackageLanguages()
        var selections = ({})
        for (var i = 0; i < packageLanguages.length; ++i)
            selections[packageLanguages[i]] = true
        languageSelections = selections
        packageSequences = projects.projectPackageSequences()
        sequenceSelections = ({})
        story.forceActiveFocus(Qt.PopupFocusReason)
    }
    onAboutToHide: { if (projects.packageCreateBusy) projects.cancelProjectPackage(); invalidate() }
    Connections {
        target: dialog.projects
        function onPackagePreviewChanged() {
            if (!dialog.opened) return
            if (dialog.projects.packagePreviewBusy) cancelButton.forceActiveFocus(Qt.PopupFocusReason)
            else if (dialog.projects.projectPackagePreview.targetPath) previewText.forceActiveFocus(Qt.PopupFocusReason)
            else story.forceActiveFocus(Qt.PopupFocusReason)
        }
        function onPackageCreateChanged() {
            if (!dialog.opened) return
            // 状态通知到达时直接读取控制器，避免多层界面绑定尚未更新而漏掉完成。
            if (dialog.projects.packageCreateBusy) cancelButton.forceActiveFocus(Qt.PopupFocusReason)
            else if (dialog.submitted) {
                dialog.submitted = false
                if (dialog.projects.packageCreateStatus.state === "completed") dialog.close()
                else story.forceActiveFocus(Qt.PopupFocusReason)
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 10
        Keys.onEscapePressed: event => { dialog.dismiss(); event.accepted = true }
        Label {
            Layout.fillWidth: true
            text: dialog.inspecting ? qsTr("正在检查作品和素材，完成后请核对范围；此步骤不会创建资料包。")
                : dialog.running ? qsTr("正在按已确认范围生成资料包，全部完成后才发布。")
                : dialog.hasPreview ? qsTr("核对以下内容后再创建。恢复资料包会生成独立作品副本。")
                : qsTr("选择需要交接或备份的内容，然后选择保存位置并查看范围预览。")
            wrapMode: Text.Wrap
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: dialog.running ? 2 : dialog.hasPreview ? 1 : 0
            ScrollView {
                clip: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width
                    spacing: 8
                    CheckBox {
                        id: story
                        objectName: "packageStoryCheck"
                        text: qsTr("故事与剧本（含简报、场次、正文、对白）")
                        checked: true
                        onCheckedChanged: {
                            if (!checked) versions.checked = false
                            dialog.invalidate()
                        }
                    }
                    CheckBox {
                        id: bible
                        objectName: "packageBibleCheck"
                        text: qsTr("创作圣经（含角色、地点和故事设定）")
                        checked: true
                        onCheckedChanged: dialog.invalidate()
                    }
                    CheckBox {
                        id: storyboard
                        objectName: "packageStoryboardCheck"
                        text: qsTr("分镜")
                        checked: true
                        onCheckedChanged: dialog.invalidate()
                    }
                    CheckBox {
                        id: references
                        objectName: "packageReferencesCheck"
                        text: qsTr("视觉参考记录")
                        checked: true
                        onCheckedChanged: dialog.invalidate()
                    }
                    CheckBox {
                        id: versions
                        objectName: "packageVersionsCheck"
                        text: qsTr("剧本版本与修改历史")
                        checked: true
                        enabled: story.checked
                        onCheckedChanged: dialog.invalidate()
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !story.checked
                        text: qsTr("未选择故事与剧本时，字幕、对白与声音记录、版本、历史及其导入原件一并排除。未选择版本时，来自版本对白的字幕也会排除；未选择圣经或分镜时，字幕对应关系需重新复核。")
                        wrapMode: Text.Wrap
                    }
                    CheckBox {
                        id: subtitles
                        objectName: "packageSubtitlesCheck"
                        text: qsTr("字幕轨与字幕文件")
                        checked: true
                        enabled: story.checked
                        onCheckedChanged: dialog.invalidate()
                    }
                    CheckBox {
                        id: sounds
                        objectName: "packageSoundsCheck"
                        text: qsTr("独立声音、配音候选与剪辑声音轨（视频内嵌声音保留）")
                        checked: true
                        enabled: story.checked
                        onCheckedChanged: dialog.invalidate()
                    }
                    CheckBox { id: sourceReport; objectName: "packageSourceReportCheck"; text: qsTr("附加来源清单报告"); checked: true; onCheckedChanged: dialog.invalidate() }
                    CheckBox { id: rightsReport; objectName: "packageRightsReportCheck"; text: qsTr("附加授权汇总报告"); checked: true; onCheckedChanged: dialog.invalidate() }
                    CheckBox { id: checkReport; objectName: "packageCheckReportCheck"; text: qsTr("附加检查报告"); checked: true; onCheckedChanged: dialog.invalidate() }
                    CheckBox {
                        id: notes
                        objectName: "packageNotesCheck"
                        text: qsTr("剪辑注释")
                        checked: true
                        onCheckedChanged: dialog.invalidate()
                    }
                    CheckBox {
                        id: sequences
                        objectName: "packageSequencesCheck"
                        text: qsTr("实际剪辑版本（逐版本选择，再按语言筛选）")
                        checked: true
                        enabled: story.checked && storyboard.checked && versions.checked
                        onCheckedChanged: dialog.invalidate()
                    }
                    Repeater {
                        model: dialog.packageSequences
                        delegate: CheckBox {
                            required property var modelData
                            Layout.fillWidth: true
                            text: modelData.name + " · " + modelData.language + " · " + modelData.episodeId
                            checked: dialog.sequenceSelections[modelData.versionId] !== false
                            enabled: sequences.checked && sequences.enabled
                            onToggled: {
                                var next = Object.assign({}, dialog.sequenceSelections)
                                next[modelData.versionId] = checked
                                dialog.sequenceSelections = next
                                dialog.invalidate()
                            }
                        }
                    }
                    CheckBox {
                        id: media
                        objectName: "packageMediaCheck"
                        text: qsTr("媒体文件（原始、生成和派生素材）")
                        checked: true
                        onCheckedChanged: dialog.invalidate()
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("语言范围（对白、剧本版本、字幕、声音设定、配音候选、剪辑版本与本地化词条）")
                        wrapMode: Text.Wrap
                    }
                    CheckBox { id: allLanguages; objectName: "packageAllLanguagesCheck"
                        text: qsTr("全部语言（保留跨语言来源和历史）"); checked: true
                        onCheckedChanged: dialog.invalidate() }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 10
                        enabled: !allLanguages.checked
                        Repeater {
                            model: dialog.packageLanguages
                            CheckBox {
                                objectName: "packageLanguageCheck_" + index
                                text: modelData
                                checked: dialog.languageSelections[modelData] !== false
                                Accessible.name: qsTr("资料包语言：") + modelData
                                onToggled: {
                                    var next = Object.assign({}, dialog.languageSelections)
                                    next[modelData] = checked
                                    dialog.languageSelections = next
                                    dialog.invalidate()
                                }
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: dialog.packageLanguages.length === 0
                        text: qsTr("作品中没有可识别的语言标签；未标记语言的数据会从受限资料包中排除。")
                        wrapMode: Text.Wrap
                    }
                }
            }
            ScrollView {
                clip: true
                TextArea {
                    id: previewText
                    objectName: "packagePreviewText"
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    text: dialog.hasPreview ? qsTr("作品：") + dialog.preview.projectName
                        + "\n\n" + qsTr("保存位置：") + dialog.preview.targetPath
                        + "\n\n" + (dialog.preview.rows || []).join("\n")
                        + ((dialog.preview.warnings || []).length ? "\n\n" + qsTr("需要留意：\n")
                            + dialog.preview.warnings.join("\n") : "") : ""
                    Accessible.name: qsTr("资料包保存位置、内容数量与缺失原件提示")
                    background: Rectangle {
                        color: "#1E2023"
                        border.color: previewText.activeFocus ? "#A4C8FF" : "#3A3D42"
                    }
                }
            }
            ColumnLayout {
                Item { Layout.fillHeight: true }
                Label {
                    Layout.fillWidth: true
                    text: dialog.task.phase || ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                ProgressBar {
                    objectName: "packageTaskProgress"
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    value: dialog.task.percent || 0
                    indeterminate: dialog.task.percent < 0 || dialog.task.state === "cancelling"
                    Accessible.name: dialog.inspecting ? qsTr("当前范围检查的进度") : qsTr("当前打包步骤的进度")
                }
                Label {
                    Layout.fillWidth: true
                    text: dialog.inspecting
                        ? (dialog.task.state === "cancelling" ? qsTr("已收到取消请求，等待当前检查结束；不会创建资料包。")
                            : qsTr("扫描目录时显示等待，检查文件时显示进度。可以按 Esc 取消。"))
                        : dialog.task.state === "cancelling"
                        ? (dialog.task.contentChanged ? qsTr("作品内容发生变化，正在取消本次打包；结束后请重新预览。")
                            : qsTr("已收到取消请求，等待当前检查结束并清理临时资料包。"))
                        : qsTr("复制与校验媒体时显示进度。生成快照和核对范围可能需要等待，期间可请求取消。")
                    wrapMode: Text.Wrap
                }
                Item { Layout.fillHeight: true }
            }
        }
        Label {
            Layout.fillWidth: true
            text: dialog.projects.errorMessage
            textFormat: Text.PlainText
            visible: text.length > 0
            color: "#F0B58A"
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            visible: !dialog.running && !dialog.hasPreview && dialog.task.state === "cancelled"
            text: dialog.operation === "preview" ? qsTr("范围检查已取消；修改作品、内容范围或保存位置后，请重新预览。")
                : dialog.task.contentChanged
                ? qsTr("作品内容已变化，本次打包已取消，请重新预览。")
                : qsTr("创建已取消，临时资料包已清理；可重新预览后再创建。")
            wrapMode: Text.Wrap
        }
        CheckBox {
            id: acknowledged
            objectName: "packageAcknowledgement"
            text: qsTr("已核对保存位置、纳入范围与缺失项")
            visible: dialog.hasPreview
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                id: cancelButton
                objectName: "cancelPackageCreation"
                text: dialog.inspecting ? qsTr("取消检查（Esc）")
                    : dialog.running ? qsTr("取消打包（Esc）") : qsTr("关闭（Esc）")
                enabled: !dialog.running || !!dialog.task.canCancel
                onClicked: dialog.dismiss()
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "editPackageContents"
                text: qsTr("修改范围")
                visible: dialog.hasPreview
                onClicked: { dialog.invalidate(); story.forceActiveFocus(Qt.TabFocusReason) }
            }
            Button {
                id: chooseFolder
                objectName: "choosePackageDestination"
                text: qsTr("选择保存位置")
                visible: !dialog.running
                onClicked: folder.open()
            }
            Button {
                objectName: "preparePackagePreview"
                text: qsTr("预览范围")
                visible: !dialog.hasPreview && !dialog.running
                enabled: dialog.destination.toString().length > 0
                onClicked: dialog.prepare()
            }
            Button {
                objectName: "confirmPackageExport"
                text: qsTr("确认创建资料包")
                highlighted: true
                visible: dialog.hasPreview
                enabled: dialog.hasPreview && acknowledged.checked
                onClicked: {
                    dialog.operation = "create"
                    dialog.submitted = dialog.projects.startProjectPackage()
                    if (!dialog.submitted) story.forceActiveFocus(Qt.TabFocusReason)
                }
            }
        }
    }
    FolderDialog {
        id: folder
        objectName: "packageDestinationDialog"
        title: qsTr("选择资料包保存位置")
        onAccepted: {
            dialog.destination = selectedFolder
            dialog.prepare()
            Qt.callLater(dialog.restoreFocus)
        }
        onRejected: Qt.callLater(dialog.restoreFocus)
    }
}
