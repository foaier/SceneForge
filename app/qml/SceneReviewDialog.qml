import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "sceneReviewDialog"
    required property var projects
    property var baseline: ({})
    property string localError: ""
    readonly property var context: baseline.context || ({})
    readonly property var impact: baseline.impact || ({})
    signal editSceneRequested(string sceneId)
    title: qsTr("场次变更复核")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(720, parent.width - 32)
    height: Math.min(570, parent.height - 32)
    closePolicy: Popup.NoAutoClose
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    function showImpact(id) {
        var snapshot = projects.sceneImpactSnapshot(id)
        if (!snapshot.context) return
        baseline = JSON.parse(JSON.stringify(snapshot))
        localError = ""
        tabs.currentIndex = 0
        open()
    }
    function keepValues() {
        if (projects.keepSceneImpactValues(baseline)) close()
        else localError = projects.errorMessage
    }
    function sceneText() {
        if (!context.scene) return ""
        var scene = context.scene
        var fields = scene.breakdown || ({})
        var names = { location: qsTr("地点"), timeOfDay: qsTr("时间"), characters: qsTr("出场角色"),
            props: qsTr("道具"), actionSummary: qsTr("动作摘要"), emotionalGoal: qsTr("情绪目标") }
        var setting = { interior: qsTr("内景"), exterior: qsTr("外景"), mixed: qsTr("内外景结合") }
        var lines = [qsTr("内外景：%1").arg(setting[fields.setting] || qsTr("待决定"))]
        Object.keys(names).forEach(key => lines.push(names[key] + "：" + (fields[key] || qsTr("待决定"))))
        lines.push(qsTr("本场视觉基调例外：%1").arg(fields.visualToneException || qsTr("沿用作品视觉基调")))
        lines.push(qsTr("本场目标：%1").arg(scene.goal || qsTr("待决定")))
        lines.push(qsTr("冲突/转折：%1").arg(scene.conflictOrTurn || qsTr("待决定")))
        lines.push(qsTr("目标时长：%1").arg(scene.targetDurationSeconds > 0 ? qsTr("%1 秒").arg(scene.targetDurationSeconds) : qsTr("待决定")))
        var linked = (context.bibleChoices || []).filter(item => (scene.bibleItemIds || []).includes(item.id))
        var kinds = { character: qsTr("角色"), location: qsTr("地点"), prop: qsTr("道具") }
        lines.push(qsTr("关联设定：%1").arg(linked.length > 0 ? linked.map(item => kinds[item.itemType] + "：" + item.name).join("、") : qsTr("未关联")))
        return lines.join("\n\n")
    }
    onOpened: content.forceActiveFocus(Qt.PopupFocusReason)
    onClosed: { baseline = ({}); localError = "" }
    Shortcut { sequence: "Escape"; enabled: dialog.visible; onActivated: dialog.close() }
    contentItem: ColumnLayout {
        spacing: 8
        Label {
            Layout.fillWidth: true
            text: dialog.context.scene ? qsTr("%1 · 场次 %2：%3").arg(dialog.context.episodeTitle)
                .arg(dialog.context.scene.sortOrder + 1).arg(dialog.context.scene.title) : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            text: dialog.impact.changeSummary || ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("这里只处理本次变化。保留当前值不会改写场次或剧本，也不会自动确认其他变更。")
            color: "#A5A8AE"
            wrapMode: Text.Wrap
        }
        TabBar {
            id: tabs
            objectName: "sceneReviewTabs"
            Layout.fillWidth: true
            TabButton { objectName: "sceneReviewEvidenceTab"; text: qsTr("本次变化") }
            TabButton { objectName: "sceneReviewCurrentTab"; text: qsTr("当前场次信息") }
            TabButton { objectName: "sceneReviewScriptTab"; text: qsTr("当前关联剧本") }
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            TextArea {
                id: content
                objectName: "sceneReviewContent"
                text: tabs.currentIndex === 0 ? (dialog.impact.evidence || "")
                    : tabs.currentIndex === 1 ? dialog.sceneText()
                    : (dialog.context.scriptBlocks || []).map((block, index) => (index + 1) + ". " + block.text).join("\n\n")
                placeholderText: qsTr("当前没有关联剧本。")
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                Accessible.name: tabs.currentIndex === 0 ? qsTr("变更前后证据，只读")
                    : tabs.currentIndex === 1 ? qsTr("当前场次信息，只读") : qsTr("当前关联剧本，只读")
                KeyNavigation.priority: KeyNavigation.BeforeItem
                KeyNavigation.tab: editButton
                KeyNavigation.backtab: tabs
            }
        }
        Label {
            objectName: "sceneReviewStatus"
            Layout.fillWidth: true
            text: dialog.projects.saveStatus !== "saved" ? qsTr("请先完成保存，再重新打开复核。")
                : dialog.impact.reviewStatus === "reviewed" ? qsTr("本次变化已复核，当前内容保留。")
                : dialog.impact.reviewStatus === "intentional" ? qsTr("已记录有意例外：%1").arg(dialog.impact.reason)
                : qsTr("待复核：请结合变化证据核对当前场次信息。")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#D7B579"
        }
        Label {
            Layout.fillWidth: true
            visible: dialog.localError !== ""
            text: dialog.localError
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: "#EE9A9A"
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                id: editButton
                objectName: "editReviewedScene"
                text: qsTr("编辑场次信息…")
                onClicked: {
                    var sceneId = dialog.context.scene.id
                    dialog.close()
                    dialog.editSceneRequested(sceneId)
                }
            }
            Item { Layout.fillWidth: true }
            Button { objectName: "closeSceneReview"; text: qsTr("关闭"); onClicked: dialog.close() }
            Button {
                objectName: "keepSceneValues"
                text: qsTr("保留当前值并标记已复核")
                highlighted: true
                enabled: dialog.projects.saveStatus === "saved" && dialog.impact.reviewStatus === "open"
                onClicked: dialog.keepValues()
            }
        }
    }
}
