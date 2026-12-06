import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "videoCandidateReviewDialog"
    required property var projects
    property string shotId: ""
    property string shotTitle: ""
    property var candidates: []
    property int comparisonIndex: -1
    property string localError: ""
    property var partialReferenceTarget: ({})
    property var selectedPartialReferenceAspects: []
    property string partialReferenceGuidance: ""
    property string partialReferenceError: ""
    property var continuityReviewTarget: ({})
    property string continuityReviewReason: ""
    property string continuityReviewError: ""
    readonly property var partialReferenceAspectOptions: [
        { key: "character", label: qsTr("角色") },
        { key: "costume", label: qsTr("服装") },
        { key: "action", label: qsTr("动作") },
        { key: "expression", label: qsTr("表情") },
        { key: "composition", label: qsTr("构图") },
        { key: "camera", label: qsTr("镜头运动") },
        { key: "environment", label: qsTr("环境") },
        { key: "lighting", label: qsTr("光线") },
        { key: "color", label: qsTr("色彩") },
        { key: "style", label: qsTr("画风") }
    ]
    signal redraftRequested(var shot, string sourceTaskId)

    title: qsTr("视频候选 · %1").arg(shotTitle)
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(760, parent.width - 32)
    height: Math.min(720, parent.height - 32)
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

    function refreshCandidates() {
        const result = []
        for (const task of projects.aiGenerationTasks) {
            if (task.operation !== "video_generate" || task.targetId !== shotId
                || task.targetType !== "shot") continue
            for (const candidate of projects.aiVideoCandidates(task.id)) {
                const item = Object.assign({}, candidate)
                let manifest = ({})
                try {
                    manifest = JSON.parse(task.contextManifestJson || "{}")
                } catch (error) {
                    manifest = ({})
                }
                const authorization = manifest.authorization || ({})
                const selectedContext = manifest.selectedContext || []
                const references = manifest.references || []
                item.taskId = task.id
                item.targetTitle = task.targetTitle || ""
                item.serviceName = task.serviceName
                item.model = task.model
                item.requestText = task.requestText || ""
                item.contextSourceSummary = selectedContext.map(source =>
                    dialog.contextSourceTitle(source))
                    .filter(title => !!title).join("、")
                item.referenceSummary = references.map(reference =>
                    dialog.referenceSummary(reference)).join("、")
                item.networkScope = manifest.networkScope || "unknown"
                item.authorizationState = authorization.state || "unknown"
                item.authorizationCheckedAt = authorization.checkedAt || ""
                result.push(item)
            }
        }
        candidates = result
        if (comparisonIndex >= candidates.length) comparisonIndex = candidates.length - 1
    }

    function showShot(shot) {
        shotId = shot.id || ""
        shotTitle = shot.title || ""
        comparisonIndex = -1
        localError = ""
        refreshCandidates()
        open()
    }

    function partialReferenceSummary(aspectKeys) {
        const labels = {}
        for (const item of partialReferenceAspectOptions) labels[item.key] = item.label
        return (aspectKeys || []).map(key => labels[key] || key).join("、")
    }

    function contextSourceTitle(source) {
        const title = (source.title || "").trim()
        if (title) return title
        const labels = {
            shots: qsTr("镜头资料"), scenes: qsTr("场次资料"),
            scriptBlocks: qsTr("剧本段落"), bibleItems: qsTr("创作设定"),
            projectBrief: qsTr("作品简报"), episodeBrief: qsTr("剧集简报")
        }
        return labels[source.type] || qsTr("作品资料")
    }

    function rightsStatusLabel(status) {
        const labels = {
            owned: qsTr("自有/原创"), licensed: qsTr("已获授权"),
            authorized: qsTr("已确认授权"), pending: qsTr("待确认"),
            restricted: qsTr("存在限制"), unusable: qsTr("禁止使用"),
            unknown: qsTr("未知，需核实")
        }
        return labels[status] || qsTr("未知，需核实")
    }

    function referenceSummary(reference) {
        const title = (reference.title || "").trim()
        const mediaType = reference.mediaType === "image" ? qsTr("图片")
            : reference.mediaType === "video" ? qsTr("视频") : qsTr("媒体")
        return qsTr("%1（%2；来源/授权：%3）")
            .arg(title || qsTr("未命名参考"))
            .arg(mediaType)
            .arg(dialog.rightsStatusLabel(reference.rightsStatus || "unknown"))
    }

    function beginPartialReference(candidate) {
        partialReferenceTarget = candidate
        const saved = ((candidate.metadata || {}).partialReference || ({}))
        selectedPartialReferenceAspects = saved.aspectKeys || []
        partialReferenceGuidance = saved.guidance || ""
        partialReferenceError = ""
        localError = ""
        partialReferenceDialog.open()
    }

    function savePartialReference() {
        if (!partialReferenceTarget.taskId || !partialReferenceTarget.id) return
        if (!projects.setAiVideoCandidatePartialReference(partialReferenceTarget.taskId,
                partialReferenceTarget.id, selectedPartialReferenceAspects,
                partialReferenceGuidance)) {
            partialReferenceError = projects.errorMessage
            return
        }
        partialReferenceError = ""
        localError = ""
        partialReferenceDialog.close()
        refreshCandidates()
    }

    function clearPartialReference() {
        if (!partialReferenceTarget.taskId || !partialReferenceTarget.id) return
        if (!projects.setAiVideoCandidatePartialReference(partialReferenceTarget.taskId,
                partialReferenceTarget.id, [], "")) {
            partialReferenceError = projects.errorMessage
            return
        }
        partialReferenceError = ""
        localError = ""
        partialReferenceDialog.close()
        refreshCandidates()
    }

    function beginContinuityReview(candidate) {
        continuityReviewTarget = candidate
        continuityReviewReason = ((candidate.metadata || {}).continuityReview || {}).reason || ""
        continuityReviewError = ""
        continuityReviewDialog.open()
    }

    function saveContinuityReview() {
        if (!continuityReviewTarget.taskId || !continuityReviewTarget.id) return
        if (!projects.setAiVideoCandidateContinuityReview(continuityReviewTarget.taskId,
                continuityReviewTarget.id, continuityReviewReason)) {
            continuityReviewError = projects.errorMessage
            return
        }
        continuityReviewError = ""
        localError = ""
        continuityReviewDialog.close()
        refreshCandidates()
    }

    function clearContinuityReview() {
        if (!continuityReviewTarget.taskId || !continuityReviewTarget.id) return
        if (!projects.setAiVideoCandidateContinuityReview(continuityReviewTarget.taskId,
                continuityReviewTarget.id, "")) {
            continuityReviewError = projects.errorMessage
            return
        }
        continuityReviewError = ""
        localError = ""
        continuityReviewDialog.close()
        refreshCandidates()
    }

    function openComparisonCandidate() {
        if (comparisonIndex < 0 || comparisonIndex >= candidates.length) return
        const candidate = candidates[comparisonIndex]
        const url = projects.aiVideoCandidateUrl(candidate.taskId, candidate.id)
        if (!url.toString()) {
            localError = qsTr("候选文件缺失或校验失败，无法预览。")
            return
        }
        localError = ""
        Qt.openUrlExternally(url)
    }

    function reviewStatusLabel(status) {
        if (status === "accepted") return qsTr("已接受")
        if (status === "alternate") return qsTr("备选")
        if (status === "rejected") return qsTr("已拒绝")
        return qsTr("待审核")
    }

    function audioStatusLabel(status) {
        if (status === "has_audio") return qsTr("含声音")
        if (status === "silent") return qsTr("静音")
        return qsTr("声音状态未知")
    }

    function review(candidate, status) {
        if (!projects.setAiVideoCandidateReviewStatus(candidate.taskId, candidate.id, status)) {
            localError = projects.errorMessage
            return
        }
        localError = ""
        refreshCandidates()
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("候选与正式镜头素材分开保存。接受一个候选会将此前接受的候选保留为备选。")
            color: "#A5A8AE"
            wrapMode: Text.WordWrap
        }

        Label {
            objectName: "videoCandidateRetentionPolicy"
            Layout.fillWidth: true
            text: qsTr("候选会随作品保留，不会自动清理；删除作品时一并删除。")
            color: "#A5A8AE"
            wrapMode: Text.WordWrap
        }

        GroupBox {
            objectName: "videoCandidateSequentialComparison"
            title: qsTr("顺序比较")
            visible: dialog.candidates.length >= 2
            Layout.fillWidth: true
            ColumnLayout {
                anchors.fill: parent
                Label {
                    Layout.fillWidth: true
                    text: dialog.comparisonIndex < 0
                        ? qsTr("按候选顺序逐个预览，比较后再接受、保留或拒绝。")
                        : qsTr("正在比较第 %1 / %2 项：%3 · %4 秒 · %5")
                            .arg(dialog.comparisonIndex + 1)
                            .arg(dialog.candidates.length)
                            .arg(dialog.candidates[dialog.comparisonIndex].format)
                            .arg((dialog.candidates[dialog.comparisonIndex]
                                .durationMilliseconds / 1000).toFixed(1))
                            .arg(dialog.reviewStatusLabel(
                                dialog.candidates[dialog.comparisonIndex].reviewStatus))
                    color: "#ECEDEF"
                    wrapMode: Text.WordWrap
                }
                RowLayout {
                    Layout.fillWidth: true
                    Button {
                        objectName: "startVideoCandidateComparison"
                        visible: dialog.comparisonIndex < 0
                        text: qsTr("开始比较")
                        onClicked: {
                            dialog.comparisonIndex = 0
                            dialog.openComparisonCandidate()
                        }
                    }
                    Button {
                        objectName: "previousVideoComparisonCandidate"
                        visible: dialog.comparisonIndex >= 0
                        enabled: dialog.comparisonIndex > 0
                        text: qsTr("上一个")
                        onClicked: {
                            --dialog.comparisonIndex
                            dialog.openComparisonCandidate()
                        }
                    }
                    Button {
                        objectName: "openVideoComparisonCandidate"
                        visible: dialog.comparisonIndex >= 0
                        text: qsTr("预览当前候选")
                        onClicked: dialog.openComparisonCandidate()
                    }
                    Button {
                        objectName: "nextVideoComparisonCandidate"
                        visible: dialog.comparisonIndex >= 0
                        enabled: dialog.comparisonIndex < dialog.candidates.length - 1
                        text: qsTr("下一个")
                        onClicked: {
                            ++dialog.comparisonIndex
                            dialog.openComparisonCandidate()
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: dialog.candidates.length === 0
            text: qsTr("当前镜头没有可审核的 AI 视频候选。导入素材可在镜头媒体关联中查看。")
            color: "#A5A8AE"
            wrapMode: Text.WordWrap
        }

        ListView {
            id: candidateList
            objectName: "videoCandidateList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 8
            model: dialog.candidates
            delegate: Rectangle {
                required property var modelData
                width: candidateList.width
                height: details.implicitHeight + 20
                radius: 6
                color: "#202226"
                border.color: "#3A3D42"

                ColumnLayout {
                    id: details
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("%1 · %2 秒 · %3 · %4")
                            .arg(dialog.reviewStatusLabel(modelData.reviewStatus))
                            .arg((modelData.durationMilliseconds / 1000).toFixed(1))
                            .arg(modelData.format)
                            .arg(dialog.audioStatusLabel(modelData.audioStatus))
                        color: "#ECEDEF"
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        objectName: "videoCandidateOrigin_" + modelData.id
                        Layout.fillWidth: true
                        text: {
                            const freshness = dialog.projects.aiVideoCandidateContextFreshness(
                                modelData.taskId)
                            const scope = modelData.networkScope === "local"
                                ? qsTr("本机服务") : modelData.networkScope === "external"
                                    ? qsTr("外部服务") : qsTr("发送范围未知")
                            const authorization = modelData.authorizationState === "authorized"
                                ? qsTr("发送前已授权 · %1").arg(modelData.authorizationCheckedAt)
                                : modelData.authorizationState === "not_required"
                                    ? qsTr("本机服务，无需外部授权") : qsTr("授权状态未记录")
                            return qsTr("关联镜头：%1\n生成来源：%2 / %3 · %4\n服务范围：%5 · 授权：%6\n输出使用权：%7\n上下文状态：%8")
                                .arg(modelData.targetTitle).arg(modelData.serviceName)
                                .arg(modelData.model).arg(modelData.generatedAt)
                                .arg(scope).arg(authorization)
                                .arg(dialog.rightsStatusLabel(modelData.rightsStatus || "unknown"))
                                .arg(freshness.message || qsTr("状态未知"))
                        }
                        color: "#A5A8AE"
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        objectName: "videoCandidateRequest_" + modelData.id
                        Layout.fillWidth: true
                        text: qsTr("生成要求：\n%1").arg(modelData.requestText || qsTr("未记录"))
                        color: "#D0D2D6"
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        objectName: "videoCandidateContext_" + modelData.id
                        Layout.fillWidth: true
                        text: qsTr("使用的文字资料：%1\n使用的媒体参考：%2")
                            .arg(modelData.contextSourceSummary || qsTr("无"))
                            .arg(modelData.referenceSummary || qsTr("无"))
                        color: "#A5A8AE"
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        objectName: "videoCandidatePartialReference_" + modelData.id
                        Layout.fillWidth: true
                        visible: (((modelData.metadata || {}).partialReference || {})
                            .aspectKeys || []).length > 0
                        text: qsTr("局部采用为参考：%1\n补充说明：%2")
                            .arg(dialog.partialReferenceSummary(
                                ((modelData.metadata || {}).partialReference || {}).aspectKeys || []))
                            .arg(((modelData.metadata || {}).partialReference || {}).guidance
                                || qsTr("无"))
                        color: "#C9B28E"
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        objectName: "videoCandidateContinuityReview_" + modelData.id
                        Layout.fillWidth: true
                        visible: !!((modelData.metadata || {}).continuityReview || {}).reason
                        text: qsTr("人工确认的有意变化：%1")
                            .arg(((modelData.metadata || {}).continuityReview || {}).reason || "")
                        color: "#C9B28E"
                        wrapMode: Text.WordWrap
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Button {
                            objectName: "previewVideoCandidate_" + modelData.id
                            text: qsTr("用系统播放器预览")
                            onClicked: {
                                const url = dialog.projects.aiVideoCandidateUrl(
                                                modelData.taskId, modelData.id)
                                if (!url.toString()) {
                                    dialog.localError = qsTr("候选文件缺失或校验失败，无法预览。")
                                    return
                                }
                                Qt.openUrlExternally(url)
                            }
                        }
                        Button {
                            objectName: "acceptVideoCandidate_" + modelData.id
                            text: modelData.reviewStatus === "alternate"
                                ? qsTr("恢复此版本") : qsTr("接受")
                            onClicked: dialog.review(modelData, "accepted")
                        }
                        Button {
                            objectName: "markVideoCandidateAlternate_" + modelData.id
                            text: qsTr("保留为备选")
                            onClicked: dialog.review(modelData, "alternate")
                        }
                        Button {
                            objectName: "partialReferenceVideoCandidate_" + modelData.id
                            text: qsTr("部分采用为参考…")
                            enabled: modelData.reviewStatus !== "rejected"
                            onClicked: dialog.beginPartialReference(modelData)
                        }
                        Button {
                            objectName: "intentionalContinuityVideoCandidate_" + modelData.id
                            text: qsTr("记录有意变化…")
                            enabled: modelData.reviewStatus !== "rejected"
                                && modelData.rightsStatus !== "unusable"
                            onClicked: dialog.beginContinuityReview(modelData)
                        }
                        Button {
                            objectName: "rejectVideoCandidate_" + modelData.id
                            text: qsTr("拒绝")
                            onClicked: dialog.review(modelData, "rejected")
                        }
                        Button {
                            objectName: "redraftVideoCandidate_" + modelData.id
                            text: qsTr("基于此候选修改再生成")
                            onClicked: {
                                const shot = dialog.projects.shots.find(
                                    item => item.id === dialog.shotId)
                                if (!shot) {
                                    dialog.localError = qsTr("关联镜头已不存在，无法继续生成。")
                                    return
                                }
                                dialog.redraftRequested(shot, modelData.taskId)
                                dialog.close()
                            }
                        }
                    }
                }
            }
        }

        Label {
            objectName: "videoCandidateReviewError"
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.localError
            color: "#F09A83"
            wrapMode: Text.WordWrap
        }

        Button {
            objectName: "closeVideoCandidateReview"
            text: qsTr("关闭")
            Layout.alignment: Qt.AlignRight
            onClicked: dialog.close()
        }
    }

    Dialog {
        id: partialReferenceDialog
        objectName: "partialVideoReferenceDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(500, parent.width - 32)
        title: qsTr("部分采用候选内容")
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("选择希望后续生成仅参考的画面要素。原候选文件和正式镜头不会被修改；这些范围会进入发送预览，实际生成效果取决于所选服务。")
                wrapMode: Text.WordWrap
                color: "#B8BBC1"
            }
            Flow {
                Layout.fillWidth: true
                Repeater {
                    objectName: "partialReferenceAspectRepeater"
                    model: dialog.partialReferenceAspectOptions
                    delegate: CheckBox {
                        required property var modelData
                        objectName: "partialReferenceAspect_" + modelData.key
                        text: modelData.label
                        Accessible.name: qsTr("局部参考要素：%1").arg(modelData.label)
                        checked: dialog.selectedPartialReferenceAspects.indexOf(
                            modelData.key) >= 0
                        onToggled: {
                            const aspects = dialog.selectedPartialReferenceAspects.slice()
                            const index = aspects.indexOf(modelData.key)
                            if (checked && index < 0) aspects.push(modelData.key)
                            else if (!checked && index >= 0) aspects.splice(index, 1)
                            dialog.selectedPartialReferenceAspects = aspects
                        }
                    }
                }
            }
            Label {
                text: qsTr("补充说明（可选）")
                color: "#ECEDEF"
            }
            TextArea {
                id: partialReferenceGuidanceField
                objectName: "partialReferenceGuidance"
                Layout.fillWidth: true
                Layout.preferredHeight: 84
                Accessible.name: qsTr("局部参考补充说明")
                placeholderText: qsTr("例如：只参考人物转身动作，不参考服装和背景。")
                text: dialog.partialReferenceGuidance
                onTextEdited: {
                    if (text.length > 1000) text = text.slice(0, 1000)
                    dialog.partialReferenceGuidance = text
                }
                wrapMode: TextEdit.Wrap
            }
            Label {
                objectName: "partialVideoReferenceError"
                Layout.fillWidth: true
                visible: dialog.partialReferenceError.length > 0
                text: dialog.partialReferenceError
                color: "#F09A83"
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "clearVideoCandidatePartialReference"
                    visible: (((dialog.partialReferenceTarget.metadata || {}).partialReference
                        || {}).aspectKeys || []).length > 0
                    text: qsTr("清除局部设定")
                    onClicked: dialog.clearPartialReference()
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("取消")
                    onClicked: partialReferenceDialog.close()
                }
                Button {
                    objectName: "saveVideoCandidatePartialReference"
                    text: qsTr("保存为局部参考")
                    enabled: dialog.selectedPartialReferenceAspects.length > 0
                    onClicked: dialog.savePartialReference()
                }
            }
        }
    }

    Dialog {
        id: continuityReviewDialog
        objectName: "videoCandidateContinuityReviewDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(500, parent.width - 32)
        title: qsTr("记录有意变化")
        standardButtons: Dialog.NoButton
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: qsTr("如果你检查候选后确认人物状态、服装或环境变化是有意安排，请说明原因。此记录不会自动判断画面差异，也不会接受、拒绝或修改候选。")
                wrapMode: Text.WordWrap
                color: "#B8BBC1"
            }
            TextArea {
                id: continuityReviewReasonField
                objectName: "videoCandidateContinuityReason"
                Layout.fillWidth: true
                Layout.preferredHeight: 96
                Accessible.name: qsTr("有意变化原因")
                placeholderText: qsTr("例如：本场时间跳转到数年后，主角年龄和服装均有变化。")
                text: dialog.continuityReviewReason
                onTextEdited: {
                    if (text.length > 2000) text = text.slice(0, 2000)
                    dialog.continuityReviewReason = text
                }
                wrapMode: TextEdit.Wrap
            }
            Label {
                objectName: "videoCandidateContinuityReviewError"
                Layout.fillWidth: true
                visible: dialog.continuityReviewError.length > 0
                text: dialog.continuityReviewError
                color: "#F09A83"
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    objectName: "clearVideoCandidateContinuityReview"
                    visible: !!((dialog.continuityReviewTarget.metadata || {})
                        .continuityReview || {}).reason
                    text: qsTr("清除标记")
                    onClicked: dialog.clearContinuityReview()
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("取消")
                    onClicked: continuityReviewDialog.close()
                }
                Button {
                    objectName: "saveVideoCandidateContinuityReview"
                    text: qsTr("保存有意变化")
                    enabled: dialog.continuityReviewReason.trim().length > 0
                    onClicked: dialog.saveContinuityReview()
                }
            }
        }
    }
}
