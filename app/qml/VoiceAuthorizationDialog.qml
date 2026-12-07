import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "voiceAuthorizationDialog"
    required property var projects
    property var baseline: ({})
    property bool dirty: false
    property string localError: ""
    property string assessment: ""
    property var currentAssets: []
    property var records: []
    readonly property string recordId: (baseline.record || {}).id || ""
    title: qsTr("声音授权记录")
    modal: true; focus: true; closePolicy: Popup.CloseOnEscape
    parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(850, parent.width - 32); height: Math.min(850, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { text: dialog.title; padding: 12; font.pixelSize: 18; color: "#ECEDEF" }
    function refreshRecords() {
        var next = projects.voiceAuthorizations
        // 仅在状态变化时重建列表，避免到期轮询反复销毁正在键盘操作的资产行。
        if (JSON.stringify(next) !== JSON.stringify(records)) records = next
        var record = records.find(item => item.id === recordId)
        assessment = record ? record.assessment.message : qsTr("尚未保存。授权确认不会创建声音克隆档案。")
        var nextAssets = record ? record.assets : []
        if (JSON.stringify(nextAssets) !== JSON.stringify(currentAssets)) currentAssets = nextAssets
        choice.currentIndex = records.findIndex(item => item.id === recordId)
    }
    function load(id) {
        baseline = projects.voiceAuthorizationSnapshot(id)
        var terms = (baseline.record || {}).terms || {}
        nameField.text = terms.name || ""; ownerField.text = terms.owner || ""
        relationship.currentIndex = ["unknown", "self", "licensed"].indexOf(terms.relationship || "unknown")
        sourceField.text = terms.source || ""; evidence.text = terms.evidence || ""; usage.text = terms.usageScope || ""
        var end = terms.expiresAt ? new Date(terms.expiresAt) : null
        expiry.text = end ? end.getFullYear() + "-" + String(end.getMonth() + 1).padStart(2, "0") + "-" + String(end.getDate()).padStart(2, "0") + " " + String(end.getHours()).padStart(2, "0") + ":" + String(end.getMinutes()).padStart(2, "0") : ""
        noExpiry.checked = !!terms.noExpiry
        commercial.currentIndex = ["unknown", "allowed", "disallowed"].indexOf(terms.commercialRights || "unknown")
        for (var index = 0; index < purposeRepeater.count; ++index) {
            var item = purposeRepeater.itemAt(index); item.checked = (terms.purposes || []).indexOf(item.modelData.value) >= 0
        }
        dirty = false; localError = ""; refreshRecords()
        choice.currentIndex = records.findIndex(item => item.id === id)
    }
    function showManager() { load(""); open() }
    function terms() {
        var purposes = []
        for (var index = 0; index < purposeRepeater.count; ++index) {
            var item = purposeRepeater.itemAt(index); if (item.checked) purposes.push(item.modelData.value)
        }
        var expiration = ""
        if (!noExpiry.checked && expiry.text.trim()) {
            var input = expiry.text.trim(), match = /^(\d{4})-(\d{2})-(\d{2}) (\d{2}):(\d{2})$/.exec(input)
            if (!match) return null
            var local = new Date(Number(match[1]), Number(match[2]) - 1, Number(match[3]), Number(match[4]), Number(match[5]))
            if (local.getFullYear() !== Number(match[1]) || local.getMonth() !== Number(match[2]) - 1 || local.getDate() !== Number(match[3]) || local.getHours() !== Number(match[4]) || local.getMinutes() !== Number(match[5])) return null
            expiration = local.toISOString()
        }
        return { name: nameField.text, owner: ownerField.text, relationship: ["unknown", "self", "licensed"][relationship.currentIndex],
            source: sourceField.text, evidence: evidence.text, usageScope: usage.text, purposes: purposes,
            expiresAt: expiration, noExpiry: noExpiry.checked,
            commercialRights: ["unknown", "allowed", "disallowed"][commercial.currentIndex] }
    }
    function save() {
        var previous = recordId
        var values = terms()
        if (!values) { localError = qsTr("请按年-月-日 时:分填写有效的本机到期时间。"); return }
        if (!projects.saveVoiceAuthorization(baseline, values)) { localError = projects.errorMessage; return }
        var all = projects.voiceAuthorizations
        load(previous || all[all.length - 1].id)
    }
    function updated(success) { if (!success) localError = projects.errorMessage; else load(recordId) }
    function confirmationSummary() {
        var value = (baseline.record || {}).terms || {}
        return qsTr("记录：%1\n声音所有者：%2\n关系：%3\n声音来源：%4\n授权依据：%5\n用途：%6\n具体范围：%7\n有效期：%8\n商业用途：%9")
            .arg(value.name || "").arg(value.owner || "")
            .arg(value.relationship === "self" ? qsTr("本人声音") : value.relationship === "licensed" ? qsTr("已获明确授权") : qsTr("待确认"))
            .arg(value.source || "").arg(value.evidence || "")
            .arg((value.purposes || []).map(item => ({ dialogue: qsTr("对白"), narration: qsTr("旁白"), music: qsTr("音乐"), effect: qsTr("音效"), lipsync: qsTr("口型同步") })[item]).join("、"))
            .arg(value.usageScope || "").arg(value.noExpiry ? qsTr("依据明确未设到期日") : expiry.text || qsTr("待确认"))
            .arg(value.commercialRights === "allowed" ? qsTr("授权明确允许；仍需核对服务条款") : value.commercialRights === "disallowed" ? qsTr("不允许") : qsTr("待确认"))
    }
    Timer { interval: 1000; running: dialog.visible; repeat: true; onTriggered: dialog.refreshRecords() }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() {
            var item = target.activeFocusItem
            if (!dialog.visible || !item || !scroll.contentItem) return
            var ancestor = item
            while (ancestor && ancestor !== form) ancestor = ancestor.parent
            if (!ancestor) return
            var point = item.mapToItem(scroll.contentItem, 0, 0)
            if (point.y < 0) scroll.contentItem.contentY = Math.max(0, scroll.contentItem.contentY + point.y - 8)
            else if (point.y + item.height > scroll.height) scroll.contentItem.contentY += point.y + item.height - scroll.height + 8
        }
    }
    Dialog {
        id: confirmation; objectName: "confirmVoiceAuthorizationDialog"; title: qsTr("单独确认声音授权")
        modal: true; parent: Overlay.overlay; anchors.centerIn: parent; width: Math.min(620, parent.width - 40)
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: ColumnLayout {
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("请核对当前记录中的声音所有者、本人或获授权关系、用途、有效期及商业权利。此记录属于用户声明，不代表系统已验证身份或服务条款。") }
            ScrollView { Layout.fillWidth: true; Layout.preferredHeight: 230; clip: true
                TextArea { readOnly: true; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; text: dialog.confirmationSummary(); Accessible.name: qsTr("待确认的声音授权完整范围") }
            }
            CheckBox { id: explicitConsent; objectName: "voiceExplicitConsent"; text: qsTr("我确认本人身份或明确授权关系，并确认上述使用范围") }
        }
        onOpened: { explicitConsent.checked = false; standardButton(Dialog.Ok).enabled = false }
        Connections { target: explicitConsent; function onToggled() { confirmation.standardButton(Dialog.Ok).enabled = explicitConsent.checked } }
        onAccepted: dialog.updated(projects.confirmVoiceAuthorization(dialog.baseline, explicitConsent.checked))
    }
    contentItem: ColumnLayout {
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"; text: qsTr("管理本作品的声音授权与关联资产。授权记录不等于克隆声音、外部服务授权或商业许可保证。") }
        RowLayout {
            ComboBox { id: choice; objectName: "voiceAuthorizationChoice"; Layout.fillWidth: true; model: dialog.records.map(item => ({ id: item.id, label: item.terms.name })); textRole: "label"; enabled: !dialog.dirty; onActivated: dialog.load(model[currentIndex].id); Accessible.name: qsTr("选择声音授权记录") }
            Button { objectName: "newVoiceAuthorization"; text: qsTr("新增"); enabled: !dialog.dirty; onClicked: dialog.load("") }
            Button { text: qsTr("放弃修改并刷新"); onClicked: dialog.load(dialog.recordId) }
        }
        ScrollView {
            id: scroll; objectName: "voiceAuthorizationScroll"; Layout.fillWidth: true; Layout.fillHeight: true; clip: true; contentWidth: availableWidth
            ColumnLayout {
                id: form
                width: scroll.availableWidth; spacing: 8
                Label { text: qsTr("记录名称") }
                TextField { id: nameField; objectName: "voiceAuthorizationName"; Layout.fillWidth: true; maximumLength: 200; onTextEdited: dialog.dirty = true; Accessible.name: qsTr("声音授权记录名称") }
                Label { text: qsTr("声音所有者") }
                TextField { id: ownerField; objectName: "voiceAuthorizationOwner"; Layout.fillWidth: true; maximumLength: 4000; onTextEdited: dialog.dirty = true; Accessible.name: qsTr("声音所有者") }
                ComboBox { id: relationship; objectName: "voiceAuthorizationRelationship"; model: [qsTr("关系待确认"), qsTr("本人声音"), qsTr("已获他人明确授权")]; onActivated: dialog.dirty = true; Accessible.name: qsTr("本人或授权关系") }
                Label { text: qsTr("声音取得来源") }
                TextField { id: sourceField; objectName: "voiceAuthorizationSource"; Layout.fillWidth: true; maximumLength: 4000; onTextEdited: dialog.dirty = true; Accessible.name: qsTr("声音来源") }
                Label { text: qsTr("授权依据／本人声明（不要填写证件号码）") }
                TextField { id: evidence; objectName: "voiceAuthorizationEvidence"; Layout.fillWidth: true; maximumLength: 4000; onTextEdited: dialog.dirty = true; Accessible.name: qsTr("声音授权依据") }
                Label { text: qsTr("授权用途") }
                Flow {
                    Layout.fillWidth: true
                    Repeater { id: purposeRepeater; model: [{ label: qsTr("对白"), value: "dialogue" }, { label: qsTr("旁白"), value: "narration" }, { label: qsTr("音乐"), value: "music" }, { label: qsTr("音效"), value: "effect" }, { label: qsTr("口型同步"), value: "lipsync" }]
                        CheckBox { required property var modelData; objectName: "voicePurpose_" + modelData.value; text: modelData.label; onToggled: dialog.dirty = true }
                    }
                }
                Label { text: qsTr("具体使用范围与限制（作品、发布场景、地区等）") }
                TextField { id: usage; objectName: "voiceAuthorizationUsage"; Layout.fillWidth: true; maximumLength: 4000; onTextEdited: dialog.dirty = true; Accessible.name: qsTr("声音具体使用范围") }
                Label { text: qsTr("到期时间（本机时间，例如 2027-01-01 00:00）") }
                TextField { id: expiry; objectName: "voiceAuthorizationExpiry"; Layout.fillWidth: true; enabled: !noExpiry.checked; onTextEdited: dialog.dirty = true; Accessible.name: qsTr("声音授权到期时间，本机时间") }
                CheckBox { id: noExpiry; objectName: "voiceAuthorizationNoExpiry"; text: qsTr("授权依据明确未设到期日"); onToggled: dialog.dirty = true }
                ComboBox { id: commercial; objectName: "voiceAuthorizationCommercial"; model: [qsTr("商业使用权待确认"), qsTr("授权明确允许商业用途"), qsTr("不允许商业用途")]; onActivated: dialog.dirty = true; Accessible.name: qsTr("声音商业用途授权") }
                RowLayout {
                    Button { objectName: "saveVoiceAuthorization"; text: qsTr("保存草稿"); onClicked: dialog.save() }
                    Button { objectName: "confirmVoiceAuthorization"; text: qsTr("查看并确认授权…"); enabled: !!dialog.recordId && !dialog.dirty; onClicked: confirmation.open() }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: dialog.assessment; color: "#D8B879" }
                RowLayout {
                    TextField { id: reason; objectName: "voiceAuthorizationRevokeReason"; Layout.fillWidth: true; placeholderText: qsTr("撤销原因"); maximumLength: 4000; Accessible.name: qsTr("声音授权撤销原因") }
                    Button { objectName: "revokeVoiceAuthorization"; text: qsTr("撤销授权"); enabled: !!dialog.recordId && !dialog.dirty && !!reason.text.trim(); onClicked: dialog.updated(projects.revokeVoiceAuthorization(dialog.baseline, reason.text)) }
                }
                Label { text: qsTr("关联音频（原件和候选保持可用）") }
                RowLayout {
                    ComboBox { id: asset; objectName: "voiceAuthorizationAsset"; Layout.fillWidth: true; model: projects.mediaAssets.filter(item => item.mediaType === "audio"); textRole: "sourceName"; Accessible.name: qsTr("关联声音资产") }
                    Button { objectName: "linkVoiceAuthorizationAsset"; text: qsTr("关联／已复核当前范围"); enabled: !!dialog.recordId && !dialog.dirty && asset.currentIndex >= 0; onClicked: dialog.updated(projects.linkVoiceAuthorizationAsset(dialog.baseline, asset.model[asset.currentIndex].id, false)) }
                }
                Repeater { model: dialog.currentAssets
                    RowLayout {
                        required property var modelData
                        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: modelData.needsReview ? "#D8B879" : "#ECEDEF"; text: modelData.name + (modelData.needsReview ? qsTr(" · 授权待复核") : qsTr(" · 已关联当前范围")) + "\n" + modelData.locations.map(item => item.episodeTitle + " · " + item.label).join("\n") }
                        Button { text: qsTr("移除关联"); enabled: !dialog.dirty; onClicked: dialog.updated(projects.linkVoiceAuthorizationAsset(dialog.baseline, modelData.assetId, true)) }
                    }
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#F1A5A5"; text: dialog.localError; visible: text.length > 0 }
        Button { text: qsTr("关闭"); onClicked: dialog.close() }
    }
}
