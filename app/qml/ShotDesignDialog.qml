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
    property string candidateTitle: ""
    property string selectedCandidateId: ""
    property bool professional: false
    property string visualToneSummary: ""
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
    height: Math.min(820, parent.height - 32)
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
        candidateTitle = ""
        selectedCandidateId = ""
        var visualTones = projects.bibleItems.filter(function(item) {
            return item.itemType === "visual_tone" && item.referenced
        })
        visualToneSummary = visualTones.length > 0
            ? visualTones.map(function(item) {
                return item.name + (item.description ? "：" + item.description : "")
            }).join("\n")
            : qsTr("当前集尚未关联视觉基调。可在创作圣经中添加视觉基调并勾选本集。")
        deviationStatus.currentIndex = design.visualToneDeviation === "intentional" ? 1 : 0
        deviationReason.text = design.visualToneDeviationReason || ""
        storyboardVersionsPanel.reset()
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
        candidate.visualToneDeviation = deviationStatus.currentIndex === 1 ? "intentional" : "none"
        candidate.visualToneDeviationReason = deviationReason.text
        if (projects.updateShotDesign(projectId, episodeId, baseline, description.text, candidate)) close()
        else localError = projects.errorMessage
    }
    function currentDesignDraft() {
        var result = Object.assign({}, design)
        result.durationSeconds = duration.text.trim() === "" ? 0 : Number(duration.text.trim())
        result.visualToneDeviation = deviationStatus.currentIndex === 1 ? "intentional" : "none"
        result.visualToneDeviationReason = deviationReason.text
        return result
    }
    function refreshBaseline() {
        var current = projects.shots.find(function(shot) { return shot.id === baseline.id })
        if (current) baseline = JSON.parse(JSON.stringify(current))
    }
    function saveCandidate() {
        if (candidateTitle.trim() === "") {
            localError = qsTr("请为候选填写名称。")
            return
        }
        var value = duration.text.trim()
        if (value !== "" && (!/^(\d+(\.\d*)?|\.\d+)$/.test(value) || !isFinite(Number(value)))) {
            localError = qsTr("预计时长请输入非负秒数，例如 3.5；留空表示待决定。")
            duration.forceActiveFocus(Qt.OtherFocusReason)
            return
        }
        if (projects.saveShotDesignCandidate(projectId, episodeId, baseline, candidateTitle,
                                              description.text, currentDesignDraft())) {
            refreshBaseline()
            var candidates = baseline.designCandidates || []
            if (candidates.length > 0) selectedCandidateId = candidates[candidates.length - 1].id
            candidateTitle = ""
            localError = ""
        } else localError = projects.errorMessage
    }
    function candidateStatusLabel(status) {
        if (status === "accepted") return qsTr("已采用")
        if (status === "rejected") return qsTr("已拒绝")
        return qsTr("待比较")
    }
    function designSummary(value) {
        if (!value) return qsTr("暂无设计内容")
        var labels = [
            ["shotSize", qsTr("景别")], ["composition", qsTr("构图")],
            ["cameraAngle", qsTr("机位")], ["cameraMovement", qsTr("运动")],
            ["subject", qsTr("主体")], ["action", qsTr("动作")],
            ["emotion", qsTr("情绪")], ["soundNotes", qsTr("声音提示")]
        ]
        var lines = []
        for (var i = 0; i < labels.length; ++i)
            if (value[labels[i][0]]) lines.push(labels[i][1] + "：" + value[labels[i][0]])
        if (Number(value.durationSeconds) > 0)
            lines.push(qsTr("预计时长：%1 秒").arg(value.durationSeconds))
        if (value.visualToneDeviation === "intentional")
            lines.push(qsTr("有意偏离视觉基调：%1").arg(value.visualToneDeviationReason || ""))
        return lines.join("\n") || qsTr("暂无专业字段")
    }
    function selectedCandidate() {
        var candidates = baseline.designCandidates || []
        for (var i = 0; i < candidates.length; ++i)
            if (candidates[i].id === selectedCandidateId) return candidates[i]
        return null
    }
    function updateCandidateStatus(candidate, rejected) {
        if (projects.setShotDesignCandidateRejected(projectId, episodeId, baseline,
                                                     candidate.id, rejected)) {
            refreshBaseline()
            localError = ""
        } else localError = projects.errorMessage
    }
    function adoptCandidate(candidate) {
        if (projects.adoptShotDesignCandidate(projectId, episodeId, baseline, candidate.id)) {
            refreshBaseline()
            description.text = baseline.description || ""
            design = Object.assign({}, baseline.design)
            duration.text = Number(design.durationSeconds) > 0 ? String(design.durationSeconds) : ""
            deviationStatus.currentIndex = design.visualToneDeviation === "intentional" ? 1 : 0
            deviationReason.text = design.visualToneDeviationReason || ""
            localError = ""
        } else localError = projects.errorMessage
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
    onClosed: { baseline = ({}); design = ({}); localError = ""; candidateTitle = ""; selectedCandidateId = "" }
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
                Rectangle { Layout.fillWidth: true; height: 1; color: "#3A3D42" }
                Label { text: qsTr("当前集关联的作品视觉基调"); font.bold: true }
                Label {
                    objectName: "shotVisualToneContext"
                    Layout.fillWidth: true
                    text: dialog.visualToneSummary
                    wrapMode: Text.Wrap
                    color: "#B8BBC2"
                    textFormat: Text.PlainText
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("镜头与基调的关系") }
                    ComboBox {
                        id: deviationStatus
                        objectName: "shotVisualToneDeviation"
                        Layout.fillWidth: true
                        model: [qsTr("遵循作品基调 / 尚未特别标注"), qsTr("有意偏离作品基调")]
                        Accessible.name: qsTr("镜头是否有意偏离作品视觉基调")
                    }
                }
                Label { text: qsTr("偏离理由（有意偏离时必填）"); visible: deviationStatus.currentIndex === 1 }
                TextArea {
                    id: deviationReason
                    objectName: "shotVisualToneDeviationReason"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 64
                    visible: deviationStatus.currentIndex === 1
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    placeholderText: qsTr("例如：这是主角记忆中的片段，刻意改用过曝的暖色调。")
                    Accessible.name: qsTr("有意偏离作品视觉基调的理由")
                    onActiveFocusChanged: if (activeFocus) dialog.reveal(this)
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: "#3A3D42" }
                Label { text: qsTr("设计候选"); font.bold: true }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("保存当前编辑草稿为候选，不会修改正式镜头；采用候选时才会更新正式设计。")
                    wrapMode: Text.Wrap
                    color: "#B8BBC2"
                }
                RowLayout {
                    Layout.fillWidth: true
                    TextField {
                        id: candidateName
                        objectName: "shotCandidateTitle"
                        Layout.fillWidth: true
                        text: dialog.candidateTitle
                        placeholderText: qsTr("候选名称，例如：低机位缓推")
                        Accessible.name: qsTr("镜头设计候选名称")
                        onTextEdited: dialog.candidateTitle = text
                    }
                    Button {
                        objectName: "saveShotDesignCandidate"
                        text: qsTr("保存为候选")
                        onClicked: dialog.saveCandidate()
                    }
                }
                Repeater {
                    id: candidateRepeater
                    objectName: "shotDesignCandidates"
                    model: dialog.baseline.designCandidates || []
                    delegate: Rectangle {
                        required property var modelData
                        objectName: "shotDesignCandidate_" + modelData.id
                        Layout.fillWidth: true
                        implicitHeight: candidateLayout.implicitHeight + 16
                        color: dialog.selectedCandidateId === modelData.id ? "#34373D" : "#2C2E33"
                        border.color: "#484B51"
                        radius: 5
                        ColumnLayout {
                            id: candidateLayout
                            anchors.fill: parent
                            anchors.margins: 8
                            RowLayout {
                                Layout.fillWidth: true
                                Label { text: modelData.title; font.bold: true; Layout.fillWidth: true; elide: Text.ElideRight }
                                Label { text: dialog.candidateStatusLabel(modelData.status); color: "#C49A57" }
                                Button {
                                    objectName: "compareShotCandidate_" + modelData.id
                                    text: qsTr("比较")
                                    Accessible.name: qsTr("比较候选：%1").arg(modelData.title)
                                    onClicked: dialog.selectedCandidateId = modelData.id
                                }
                                Button {
                                    objectName: "adoptShotCandidate_" + modelData.id
                                    text: qsTr("采用")
                                    enabled: modelData.status !== "rejected"
                                    Accessible.name: qsTr("采用候选：%1").arg(modelData.title)
                                    onClicked: dialog.adoptCandidate(modelData)
                                }
                                Button {
                                    objectName: "rejectShotCandidate_" + modelData.id
                                    text: modelData.status === "rejected" ? qsTr("恢复") : qsTr("拒绝")
                                    enabled: modelData.status !== "accepted"
                                    Accessible.name: modelData.status === "rejected"
                                        ? qsTr("恢复候选：%1").arg(modelData.title)
                                        : qsTr("拒绝候选：%1").arg(modelData.title)
                                    onClicked: dialog.updateCandidateStatus(modelData, modelData.status !== "rejected")
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: modelData.description || qsTr("没有额外画面描述")
                                wrapMode: Text.Wrap
                                color: "#B8BBC2"
                            }
                        }
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    visible: dialog.selectedCandidate() !== null
                    Label { text: qsTr("当前正式设计"); font.bold: true }
                    Label { text: qsTr("选中候选：%1").arg(dialog.selectedCandidate() ? dialog.selectedCandidate().title : ""); font.bold: true }
                    Text {
                        Layout.fillWidth: true
                        text: (dialog.baseline.description || qsTr("没有画面描述")) + "\n" + dialog.designSummary(dialog.baseline.design)
                        wrapMode: Text.Wrap
                        color: "#D3D5D9"
                    }
                    Text {
                        Layout.fillWidth: true
                        text: dialog.selectedCandidate()
                            ? (dialog.selectedCandidate().description || qsTr("没有画面描述")) + "\n" + dialog.designSummary(dialog.selectedCandidate().design)
                            : ""
                        wrapMode: Text.Wrap
                        color: "#D3D5D9"
                    }
                }
                ShotboardVersionsPanel {
                    id: storyboardVersionsPanel
                    objectName: "shotboardVersionsPanel"
                    Layout.fillWidth: true
                    projects: dialog.projects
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
