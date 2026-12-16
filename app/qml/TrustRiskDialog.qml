import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "trustRiskDialog"
    required property var projects
    signal inspectAsset(string key)
    property var workspace: ({})
    property var rules: []
    property var selected: ({})
    property var history: []
    property int historyOffset: 0
    property bool historyHasMore: false
    property string localError: ""
    property bool dirty: false
    readonly property var kinds: ["project", "episode", "shot", "sequence", "media", "image", "font", "text", "script_version", "document", "dialogue", "subtitle", "voice_authorization"]
    readonly property var kindLabels: [qsTr("作品"), qsTr("剧集"), qsTr("镜头"), qsTr("成片"), qsTr("声音 / 视频"), qsTr("图片"), qsTr("字体"), qsTr("正文"), qsTr("剧本版本"), qsTr("文档"), qsTr("对白"), qsTr("字幕"), qsTr("声音许可")]
    title: qsTr("内容风险规则与检查")
    parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(880, parent.width - 32); height: Math.min(840, parent.height - 32)
    modal: true; focus: true; closePolicy: Popup.CloseOnEscape
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; textFormat: Text.PlainText; padding: 12; color: "#ECEDEF"; font.pixelSize: 18 }
    function load() {
        workspace = projects.trustRiskWorkspace()
        if (!workspace.ready) { localError = workspace.error; return }
        rules = workspace.rules.slice(); dirty = false; localError = ""
        ruleChoice.currentIndex = rules.length ? 0 : -1
        selected = rules.length ? Object.assign({}, rules[0]) : ({})
        history = []; historyOffset = 0; moreHistory()
    }
    function showManager() { load(); open() }
    function edit(field, value) {
        var selectedIndex = ruleChoice.currentIndex
        var next = Object.assign({}, selected); next[field] = value; selected = next
        var list = rules.slice(); list[selectedIndex] = next; rules = list; ruleChoice.currentIndex = selectedIndex; dirty = true
    }
    function moreHistory() {
        var result = projects.trustHistory(workspace.key || "", historyOffset)
        if (!result.ready) { localError = result.error; return }
        history = history.concat(result.records.filter(item => item.scope === "trust_risk_review" || item.scope === "trust_risk_rules"))
        historyOffset = result.nextOffset; historyHasMore = result.hasMore
    }
    function decide(id, state, reason) {
        if (projects.reviewTrustRisk(workspace, id, state, reason)) load()
        else localError = projects.errorMessage
    }
    Connections {
        target: dialog.projects
        function onProjectChanged() { if (dialog.visible && dialog.workspace.projectId !== dialog.projects.currentProjectId) dialog.close() }
    }
    Connections {
        target: dialog.contentItem.Window.window
        function onActiveFocusItemChanged() { if (dialog.visible) FocusNavigation.reveal(dialog.contentItem.Window.window.activeFocusItem) }
    }
    contentItem: ColumnLayout {
        Label { Layout.fillWidth: true; text: dialog.workspace.notice || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#A5A8AE" }
        Label { Layout.fillWidth: true; visible: !!dialog.localError; text: dialog.localError; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: "#F2B8B5"; Accessible.name: text }
        ScrollView {
            id: scroll; Layout.fillHeight: true; Layout.fillWidth: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 8
                ComboBox {
                    id: ruleChoice; objectName: "riskRuleChoice"; Layout.fillWidth: true
                    model: dialog.rules; textRole: "title"; Accessible.name: qsTr("选择检查规则")
                    onActivated: dialog.selected = Object.assign({}, dialog.rules[currentIndex])
                }
                RowLayout {
                    Button { objectName: "riskAddRule"; text: qsTr("新建文字规则"); enabled: dialog.rules.length < 100
                        onClicked: {
                            var rule = {id: "user_" + Date.now(), title: qsTr("自定义规则"), matcher: "contains", pattern: "", kinds: ["text", "script_version", "subtitle", "dialogue"], enabled: true, source: qsTr("用户自定义"), version: "1", updatedAt: new Date().toISOString().slice(0, 10)}
                            dialog.rules = dialog.rules.concat([rule]); ruleChoice.currentIndex = dialog.rules.length - 1
                            dialog.selected = rule; dialog.dirty = true
                        } }
                    Button { text: qsTr("移除所选规则"); enabled: ruleChoice.currentIndex >= 0
                        onClicked: {
                            var next = dialog.rules.slice(); next.splice(ruleChoice.currentIndex, 1); dialog.rules = next
                            ruleChoice.currentIndex = next.length ? 0 : -1; dialog.selected = next.length ? Object.assign({}, next[0]) : ({}); dialog.dirty = true
                        } }
                }
                ColumnLayout {
                    Layout.fillWidth: true; visible: !!dialog.selected.id
                    CheckBox { text: qsTr("启用此规则"); checked: !!dialog.selected.enabled; onClicked: dialog.edit("enabled", checked) }
                    Repeater {
                        model: [{key: "title", label: qsTr("规则名称")}, {key: "source", label: qsTr("规则依据 / 来源")}, {key: "version", label: qsTr("规则版本")}, {key: "updatedAt", label: qsTr("更新日期 YYYY-MM-DD")}]
                        ColumnLayout { required property var modelData; Layout.fillWidth: true
                            Label { text: parent.modelData.label; color: "#A5A8AE" }
                            TextField { Layout.fillWidth: true; text: dialog.selected[parent.modelData.key] || ""; maximumLength: 2000
                                Accessible.name: parent.modelData.label; onTextEdited: dialog.edit(parent.modelData.key, text) }
                        }
                    }
                    Label { text: qsTr("检查方式"); color: "#A5A8AE" }
                    ComboBox {
                        objectName: "riskMatcher"; Layout.fillWidth: true; Accessible.name: qsTr("检查方式")
                        model: [qsTr("文字包含关键词"), qsTr("授权状态"), qsTr("来源未知"), qsTr("提醒人工检查"), qsTr("声音许可状态")]
                        currentIndex: ["contains", "rights", "origin_unknown", "manual", "voice"].indexOf(dialog.selected.matcher)
                        onActivated: dialog.edit("matcher", ["contains", "rights", "origin_unknown", "manual", "voice"][currentIndex])
                    }
                    TextField { objectName: "riskPattern"; Layout.fillWidth: true; visible: dialog.selected.matcher === "contains"
                        text: dialog.selected.pattern || ""; placeholderText: qsTr("匹配文字（不识别画面或音频内容）"); Accessible.name: placeholderText
                        maximumLength: 2000; onTextEdited: dialog.edit("pattern", text) }
                    Label { text: qsTr("检查范围"); color: "#A5A8AE" }
                    Flow { Layout.fillWidth: true; spacing: 4
                        Repeater { model: dialog.kinds
                            CheckBox { required property string modelData; required property int index
                                text: dialog.kindLabels[index]; checked: (dialog.selected.kinds || []).indexOf(modelData) >= 0
                                onClicked: { var scope = (dialog.selected.kinds || []).filter(item => item !== modelData); if (checked) scope.push(modelData); dialog.edit("kinds", scope) }
                            }
                        }
                    }
                }
                RowLayout {
                    Button { objectName: "riskSaveRules"; text: qsTr("保存规则"); enabled: dialog.dirty
                        onClicked: { if (dialog.projects.saveTrustRiskRules(dialog.workspace, dialog.rules)) dialog.load(); else dialog.localError = dialog.projects.errorMessage } }
                    Button { objectName: "riskRun"; text: qsTr("重新检查"); enabled: !dialog.dirty
                        onClicked: { var result = dialog.projects.runTrustRiskReview(); if (result.ready) dialog.load(); else dialog.localError = result.error } }
                }
                Label { objectName: "riskCurrentState"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#E9C477"
                    text: dialog.workspace.current ? qsTr("当前依据的检查结果；处理选择不改写作品") : qsTr("待检查 / 依据已变化，旧结果仅供查看") }
                Repeater {
                    model: (dialog.workspace.report || {}).findings || []
                    Frame {
                        required property var modelData; Layout.fillWidth: true
                        ColumnLayout { width: parent.width
                            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#ECEDEF"
                                text: modelData.title + " · " + modelData.rule.title + "\n" + ({recorded_fact: qsTr("记录事实"), rule_match: qsTr("规则匹配"), model_judgment: qsTr("模型判断"), uncertain: qsTr("不确定")})[modelData.classification]
                                    + "\n" + modelData.evidence + "\n" + qsTr("依据：%1 · 版本 %2 · %3").arg(modelData.rule.source).arg(modelData.rule.version).arg(modelData.rule.updatedAt)
                                    + "\n" + qsTr("处理：%1；%2").arg(({open: qsTr("待处理"), ignored: qsTr("已忽略"), addressed: qsTr("已处理")})[modelData.status]).arg(modelData.reason || "") }
                            Repeater { model: modelData.impact || []
                                Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: "#A5A8AE"; text: qsTr("影响：%1").arg(modelData.title) }
                            }
                            Button { text: qsTr("定位内容及引用"); onClicked: dialog.inspectAsset(modelData.key) }
                            TextField { id: reason; Layout.fillWidth: true; maximumLength: 2000; placeholderText: qsTr("处理理由"); Accessible.name: qsTr("处理此风险的理由") }
                            RowLayout {
                                Button { text: qsTr("忽略"); enabled: dialog.workspace.current && !dialog.dirty && !!reason.text.trim(); onClicked: dialog.decide(modelData.id, "ignored", reason.text) }
                                Button { text: qsTr("标记已处理"); enabled: dialog.workspace.current && !dialog.dirty && !!reason.text.trim(); onClicked: dialog.decide(modelData.id, "addressed", reason.text) }
                                Button { text: qsTr("恢复待处理"); enabled: dialog.workspace.current && !dialog.dirty; onClicked: dialog.decide(modelData.id, "open", "") }
                            }
                        }
                    }
                }
                Label { text: qsTr("规则与处理历史"); color: "#ECEDEF"; font.bold: true }
                Repeater { model: dialog.history
                    Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText; color: "#A5A8AE"
                        text: modelData.recordedAt + " · " + (modelData.scope === "trust_risk_rules" ? qsTr("规则更新") : qsTr("检查 / 处理")) + "\n" + JSON.stringify(modelData.data) }
                }
                Button { text: qsTr("更多历史"); visible: dialog.historyHasMore; onClicked: dialog.moreHistory() }
            }
        }
        RowLayout {
            Button { text: qsTr("重新载入"); onClicked: dialog.load() }
            Item { Layout.fillWidth: true }
            Button { objectName: "riskClose"; text: qsTr("关闭（Esc）"); onClicked: dialog.close() }
        }
    }
}
