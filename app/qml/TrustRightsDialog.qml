import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog
    objectName: "trustRightsDialog"
    required property var projects
    signal locateContent(var target)
    property var assets: []
    property var baseline: ({})
    property var values: ({})
    property var history: []
    property bool historyHasMore: false
    property int historyOffset: 0
    property bool dirty: false
    property string localError: ""
    readonly property var asset: baseline.asset || {}
    readonly property string selectedKey: baseline.key || ""
    readonly property var credentialInspector: projects.credentialInspector
    readonly property var credential: credentialInspector.result.key === selectedKey ? credentialInspector.result : (asset.credential || {})
    readonly property var fieldDefinitions: [
        { key: "owner", label: qsTr("作者 / 所有者") }, { key: "acquiredFrom", label: qsTr("取得来源") },
        { key: "licenseType", label: qsTr("授权类型") }, { key: "restrictions", label: qsTr("使用限制") },
        { key: "regions", label: qsTr("使用地区") }, { key: "validUntil", label: qsTr("有效期（YYYY-MM-DD，未知留空）") },
        { key: "attribution", label: qsTr("署名要求") }, { key: "evidenceNote", label: qsTr("线下授权 / 权利证明说明") },
        { key: "notes", label: qsTr("备注") }, { key: "service", label: qsTr("生成服务（未知留空）") },
        { key: "generatedAt", label: qsTr("生成时间（ISO 日期时间，未知留空）") }
    ]
    title: qsTr("来源与权利")
    modal: true; focus: true; closePolicy: Popup.CloseOnEscape
    parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(880, parent.width - 32); height: Math.min(840, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    header: Label { textFormat: Text.PlainText; text: dialog.title; padding: 12; font.pixelSize: 18; color: "#ECEDEF" }
    function statusText(value) {
        return ({confirmed: qsTr("已确认（用户声明）"), restricted: qsTr("有限制"), pending: qsTr("待确认"),
            expired: qsTr("已过期"), unusable: qsTr("不可使用")})[value] || qsTr("待确认")
    }
    function kindText(value) {
        return ({project: qsTr("作品"), episode: qsTr("剧集"), shot: qsTr("镜头"), sequence: qsTr("成片版本"),
            media: qsTr("媒体"), image: qsTr("图片"), font: qsTr("字体"), text: qsTr("文字"),
            script_version: qsTr("剧本版本"), document: qsTr("文档"), dialogue: qsTr("对白"), subtitle: qsTr("字幕"), voice_authorization: qsTr("声音许可")})[value] || value
    }
    function edit(key, value) { var next = Object.assign({}, values); next[key] = value; values = next; dirty = true }
    function refreshAssets() {
        assets = projects.trustAssets.map(function(item) {
            return Object.assign({}, item, {display: kindText(item.kind) + " · " + item.title + " · " + statusText(item.status)})
        })
    }
    function load(key) {
        var next = projects.trustAssetSnapshot(key)
        if (!next.ready) { localError = next.error || qsTr("无法读取来源资料。"); return }
        baseline = next; values = Object.assign({}, next.asset.userDeclaration); dirty = false; localError = ""
        refreshAssets(); assetChoice.currentIndex = assets.findIndex(item => item.key === key)
        rightsStatus.currentIndex = ["pending", "confirmed", "restricted", "expired", "unusable"].indexOf(values.status)
        commercial.currentIndex = ["unknown", "allowed", "restricted", "prohibited"].indexOf(values.commercialUse)
        origin.currentIndex = ["unknown", "human", "ai_assisted", "ai_generated"].indexOf(values.origin)
        history = []; historyOffset = 0; loadHistory()
    }
    function loadHistory() {
        var result = projects.trustHistory(selectedKey, historyOffset)
        if (!result.ready) { localError = result.error; return }
        history = history.concat(result.records); historyOffset = result.nextOffset; historyHasMore = result.hasMore
    }
    function showManager(key) {
        refreshAssets()
        if (!assets.length) { localError = qsTr("请先打开作品。"); return }
        load(key || assets[0].key); open()
    }
    function navigate(key) {
        if (dirty) { localError = qsTr("请先保存资料，或点击“重新载入”放弃当前修改。"); return }
        load(key)
    }
    function sourceTitle(key) { var item = assets.find(item => item.key === key); return item ? item.display : key }
    function observedText() {
        var data = asset.observed || {}
        return qsTr("系统观察：%1\n文件：%2\n内容摘要：%3\n记录时间：%4\n创作来源：%5\n生成服务：%6\n生成时间：%7\n服务权利条款：%8")
            .arg(kindText(asset.kind || "")).arg(data.path || qsTr("非文件对象"))
            .arg(data.sha256 || data.contentDigest || qsTr("无文件摘要"))
            .arg(data.createdAt || qsTr("未知"))
            .arg(data.origin === "ai_assisted" ? qsTr("AI 辅助 / 生成后修改") : data.origin === "ai_generated" ? qsTr("AI 生成") : qsTr("未知；不据导入动作推断为人工创作"))
            .arg(data.service || (data.generation || {}).backend || qsTr("未知"))
            .arg(data.generatedAt || (data.generation || {}).generatedAt || qsTr("未知"))
            .arg((data.generation || {}).serviceRights || qsTr("未知 / 待确认，不保证可商用、排他或全球发布权"))
    }
    Connections {
        target: dialog.projects
        function onProjectChanged() {
            if (dialog.visible && (!dialog.projects.hasOpenProject || dialog.baseline.projectId !== dialog.projects.currentProjectId)) dialog.close()
        }
    }
    contentItem: ColumnLayout {
        spacing: 8
        Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("记录来源、使用条件与已知引用。用户填写的授权不代表系统已验证权利。"); wrapMode: Text.Wrap; color: "#A5A8AE" }
        ComboBox {
            id: assetChoice; objectName: "trustAssetChoice"; Layout.fillWidth: true; model: dialog.assets; textRole: "display"
            Accessible.name: qsTr("选择来源与权利对象")
            onActivated: {
                var key = dialog.assets[currentIndex].key
                if (dialog.dirty) { currentIndex = dialog.assets.findIndex(item => item.key === dialog.selectedKey); dialog.navigate(key) }
                else dialog.load(key)
            }
        }
        Label { textFormat: Text.PlainText; Layout.fillWidth: true; visible: dialog.localError.length > 0; text: dialog.localError; color: "#F2B8B5"; wrapMode: Text.Wrap; Accessible.name: text }
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; clip: true; contentWidth: availableWidth
            ColumnLayout {
                width: scroll.availableWidth; spacing: 8
                Label { textFormat: Text.PlainText; text: dialog.asset.needsReview ? qsTr("来源或权利尚待复核") : qsTr("当前依据已由用户复核"); color: "#ECEDEF"; wrapMode: Text.Wrap; Layout.fillWidth: true }
                Label { textFormat: Text.PlainText; text: dialog.observedText(); color: "#A5A8AE"; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
                Label { text: qsTr("C2PA 来源凭证"); font.bold: true; color: "#ECEDEF" }
                Label { Layout.fillWidth: true; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; color: "#A5A8AE"
                    text: dialog.credential.message || qsTr("尚未检查来源凭证。凭证声明不等于内容真实或已获商业授权。") }
                Label { Layout.fillWidth: true; visible: dialog.credential.state === "recognized"; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; color: "#ECEDEF"
                    text: qsTr("签名：%1；文件绑定：%2；证书信任：%3\n签名者声明：%4\n验证详情：%5")
                        .arg(dialog.credential.signatureStatus === "validated" ? qsTr("验证通过") : qsTr("未验证通过"))
                        .arg(dialog.credential.contentBindingStatus === "matched" ? qsTr("匹配") : qsTr("未验证通过"))
                        .arg(dialog.credential.certificateTrust === "trusted_by_tool" ? qsTr("工具信任配置认可") : qsTr("未建立信任"))
                        .arg(JSON.stringify(dialog.credential.claims || {})).arg(JSON.stringify(dialog.credential.validationResults || {})) }
                RowLayout {
                    Button { objectName: "trustInspectCredential"; text: qsTr("检查本地文件凭证"); enabled: !dialog.dirty && !dialog.credentialInspector.busy && !!(dialog.asset.observed || {}).path
                        onClicked: dialog.credentialInspector.inspect(dialog.selectedKey) }
                    Button { text: qsTr("取消凭证检查"); visible: dialog.credentialInspector.busy; onClicked: dialog.credentialInspector.cancel() }
                }
                Label { textFormat: Text.PlainText; text: qsTr("用户声明"); font.bold: true; color: "#ECEDEF" }
                Label { textFormat: Text.PlainText; text: qsTr("授权状态"); color: "#A5A8AE" }
                ComboBox { id: rightsStatus; objectName: "trustRightsStatus"; Layout.fillWidth: true; Accessible.name: qsTr("授权状态")
                    model: [qsTr("待确认"), qsTr("已确认（用户声明）"), qsTr("有限制"), qsTr("已过期"), qsTr("不可使用")]
                    onActivated: dialog.edit("status", ["pending", "confirmed", "restricted", "expired", "unusable"][currentIndex]) }
                Label { textFormat: Text.PlainText; text: qsTr("商业用途"); color: "#A5A8AE" }
                ComboBox { id: commercial; objectName: "trustCommercialUse"; Layout.fillWidth: true; Accessible.name: qsTr("商业用途")
                    model: [qsTr("未知"), qsTr("允许（用户声明）"), qsTr("受限制"), qsTr("禁止")]
                    onActivated: dialog.edit("commercialUse", ["unknown", "allowed", "restricted", "prohibited"][currentIndex]) }
                Label { textFormat: Text.PlainText; text: qsTr("创作来源"); color: "#A5A8AE" }
                ComboBox { id: origin; objectName: "trustOrigin"; Layout.fillWidth: true; Accessible.name: qsTr("用户声明的创作来源")
                    model: [qsTr("未知"), qsTr("人工创作"), qsTr("AI 辅助修改"), qsTr("AI 生成")]
                    onActivated: dialog.edit("origin", ["unknown", "human", "ai_assisted", "ai_generated"][currentIndex]) }
                Repeater {
                    model: dialog.fieldDefinitions
                    ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label { textFormat: Text.PlainText; text: parent.modelData.label; color: "#A5A8AE" }
                        TextField {
                            objectName: "trustField_" + parent.modelData.key; Layout.fillWidth: true
                            Accessible.name: parent.modelData.label; text: dialog.values[parent.modelData.key] || ""
                            placeholderText: parent.modelData.label; maximumLength: 8000
                            onTextEdited: dialog.edit(parent.modelData.key, text)
                        }
                    }
                }
                Label { textFormat: Text.PlainText; text: qsTr("补充衍生来源关联"); font.bold: true; color: "#ECEDEF" }
                ComboBox { id: sourceChoice; objectName: "trustSourceChoice"; Layout.fillWidth: true; model: dialog.assets; textRole: "display"; Accessible.name: qsTr("选择来源资产") }
                Button { objectName: "trustAddSource"; text: qsTr("添加所选来源"); enabled: sourceChoice.currentIndex >= 0
                    onClicked: {
                        var keys = (dialog.values.sourceKeys || []).slice(), key = dialog.assets[sourceChoice.currentIndex].key
                        if (keys.indexOf(key) < 0) { keys.push(key); dialog.edit("sourceKeys", keys) }
                    } }
                Repeater {
                    model: dialog.values.sourceKeys || []
                    RowLayout {
                        required property string modelData
                        Layout.fillWidth: true
                        Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: dialog.sourceTitle(parent.modelData); color: "#ECEDEF"; wrapMode: Text.Wrap }
                        Button { text: qsTr("移除关联"); onClicked: { var key = parent.modelData; dialog.edit("sourceKeys", dialog.values.sourceKeys.filter(item => item !== key)) } }
                    }
                }
                Label { textFormat: Text.PlainText; text: qsTr("来源权利与已知引用"); font.bold: true; color: "#ECEDEF" }
                Repeater {
                    model: dialog.asset.rightsWarnings || []
                    Label { textFormat: Text.PlainText; required property var modelData; Layout.fillWidth: true; text: modelData.title + " · " + dialog.statusText(modelData.status); color: "#E9C477"; wrapMode: Text.Wrap }
                }
                Repeater {
                    model: dialog.asset.sourceAssets || []
                    Button { required property var modelData; Layout.fillWidth: true; text: qsTr("查看来源：%1").arg(modelData.title); onClicked: dialog.navigate(modelData.key) }
                }
                Repeater {
                    model: dialog.asset.affectedLocations || []
                    Button { required property var modelData; Layout.fillWidth: true; text: qsTr("引用位置：%1 · %2").arg(dialog.kindText(modelData.kind)).arg(modelData.title); onClicked: dialog.navigate(modelData.key) }
                }
                Repeater {
                    model: dialog.asset.locations || []
                    Button { required property var modelData; Layout.fillWidth: true
                        text: qsTr("打开引用内容：%1%2").arg(modelData.title).arg(modelData.firstFrame !== undefined ? qsTr(" · 第 %1 帧").arg(modelData.firstFrame) : "")
                        enabled: !dialog.dirty
                        onClicked: { dialog.close(); dialog.locateContent(modelData) } }
                }
                Label { textFormat: Text.PlainText; text: qsTr("授权与复核历史"); font.bold: true; color: "#ECEDEF" }
                Repeater {
                    model: dialog.history
                    Label { textFormat: Text.PlainText;
                        required property var modelData
                        Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: "#A5A8AE"
                        text: modelData.recordedAt + " · " + (modelData.scope === "trust_ack" ? qsTr("用户复核当前依据")
                            : modelData.scope === "trust_change" ? qsTr("内容 / 关联修改：%1").arg((modelData.data.changedFields || []).join("、"))
                            : modelData.scope === "trust_generation" ? qsTr("生成记录：%1；%2；服务：%3；时间：%4").arg(modelData.data.operation || "").arg(modelData.data.origin || "").arg(modelData.data.service || qsTr("未知")).arg(modelData.data.generatedAt || qsTr("未知"))
                            : modelData.scope === "trust_credential" ? qsTr("本机凭证检查：%1").arg(modelData.data.message || "")
                            : qsTr("权利资料变更：%1；所有者：%2；证明说明：%3").arg(dialog.statusText(modelData.data.status)).arg(modelData.data.owner || qsTr("未知")).arg(modelData.data.evidenceNote || qsTr("未知")))
                    }
                }
                Button { visible: dialog.historyHasMore; text: qsTr("加载更早记录"); onClicked: dialog.loadHistory() }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Button { objectName: "trustReload"; text: qsTr("重新载入"); onClicked: dialog.load(dialog.selectedKey) }
            Button { objectName: "trustSave"; text: qsTr("保存权利资料"); enabled: dialog.dirty
                onClicked: { if (dialog.projects.saveTrustRights(dialog.baseline, dialog.values)) dialog.load(dialog.selectedKey); else dialog.localError = dialog.projects.errorMessage } }
            Button { objectName: "trustAcknowledge"; text: qsTr("已复核当前依据"); enabled: !dialog.dirty
                onClicked: { if (dialog.projects.acknowledgeTrustAsset(dialog.baseline)) dialog.load(dialog.selectedKey); else dialog.localError = dialog.projects.errorMessage } }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
    Connections {
        target: dialog.contentItem.Window.window
        function onActiveFocusItemChanged() { if (dialog.visible) FocusNavigation.reveal(dialog.contentItem.Window.window.activeFocusItem) }
    }
}
