import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog

    required property var settingsController
    NativeSpeechDialog { id: nativeSpeechSettings; settingsMode: true; speech: speechGenerationController }

    objectName: "aiServiceSettingsDialog"
    modal: true
    title: qsTr("AI 服务配置")
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(860, parent.width - 32)
    height: Math.min(650, parent.height - 32)
    focus: true
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    palette.highlightedText: "#17191B"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    footer: DialogButtonBox {
        Button { objectName: "openNativeSpeechSettings"; text: qsTr("本机语音设置…"); DialogButtonBox.buttonRole: DialogButtonBox.ActionRole; onClicked: nativeSpeechSettings.showSettings() }
        Button { text: qsTr("关闭"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
        onRejected: dialog.close()
        background: Rectangle { color: "#27292D" }
    }

    property string selectedProfileId: ""
    property var disclosureDraft: ({})
    readonly property var disclosureFields: [
        {key: "retention", label: qsTr("输入保存期限")}, {key: "training", label: qsTr("是否用于模型训练")},
        {key: "cost", label: qsTr("费用与估算限制")}, {key: "quota", label: qsTr("额度")},
        {key: "limits", label: qsTr("生成限制")}, {key: "rights", label: qsTr("商业使用与权利条款")},
        {key: "deletionChannel", label: qsTr("服务端删除渠道")}, {key: "deletionLimits", label: qsTr("服务端删除限制")},
        {key: "sourceUrl", label: qsTr("资料来源链接")}, {key: "reviewedAt", label: qsTr("资料核对日期（YYYY-MM-DD）")},
        {key: "reviewAfter", label: qsTr("下次复核日期（YYYY-MM-DD）")}
    ]
    readonly property var selectedProfile: findSelectedProfile()

    function findSelectedProfile() {
        var profiles = settingsController.profiles
        for (var index = 0; index < profiles.length; ++index) {
            if (profiles[index].id === selectedProfileId)
                return profiles[index]
        }
        return ({})
    }

    function capabilityLabel(capability) {
        if (capability === "image") return qsTr("图片")
        if (capability === "video") return qsTr("视频")
        return qsTr("文本")
    }

    function capabilityIndex(capability) {
        return ["text", "image", "video"].indexOf(capability)
    }

    function loadProfile(profile) {
        selectedProfileId = profile.id
        serviceNameField.text = profile.name
        capabilityBox.currentIndex = capabilityIndex(profile.capability)
        endpointField.text = profile.endpoint
        modelField.text = profile.model
        handlingNoteField.text = profile.dataHandlingNote
        disclosureDraft = Object.assign({}, profile.disclosure || {})
        apiKeyField.clear()
    }

    function clearForm() {
        selectedProfileId = ""
        serviceNameField.clear()
        capabilityBox.currentIndex = 0
        endpointField.clear()
        modelField.clear()
        handlingNoteField.text = qsTr("服务的数据保留和训练方式未知。")
        disclosureDraft = ({})
        apiKeyField.clear()
    }

    onOpened: serviceNameField.forceActiveFocus(Qt.PopupFocusReason)

    Connections {
        target: dialog.contentItem.Window.window
        function onActiveFocusItemChanged() { focusRevealTimer.restart() }
    }
    Timer {
        id: focusRevealTimer
        interval: 16
        onTriggered: if (dialog.opened)
            FocusNavigation.reveal(dialog.contentItem.Window.window.activeFocusItem)
    }

    contentItem: ScrollView {
        id: settingsScroll
        objectName: "aiServiceSettingsScroll"
        clip: true
        contentWidth: availableWidth
        contentHeight: settingsColumns.height
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        onContentHeightChanged: focusRevealTimer.restart()

        RowLayout {
        id: settingsColumns
        width: settingsScroll.availableWidth
        height: Math.max(650, implicitHeight, settingsScroll.availableHeight)
        spacing: 18

        ColumnLayout {
            Layout.preferredWidth: 260
            Layout.fillHeight: true
            spacing: 10

            Text {
                text: qsTr("已配置服务")
                color: "#ECEDEF"
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }

            ListView {
                id: serviceList
                objectName: "aiServiceProfileList"
                Accessible.name: qsTr("已配置的 AI 服务")
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 6
                model: dialog.settingsController.profiles

                delegate: ItemDelegate {
                    required property var modelData
                    width: ListView.view.width
                    highlighted: modelData.id === dialog.selectedProfileId
                    Accessible.name: qsTr("服务：%1；%2；%3%4")
                        .arg(modelData.name)
                        .arg(dialog.capabilityLabel(modelData.capability))
                        .arg(modelData.networkScope === "local" ? qsTr("本机") : qsTr("外部"))
                        .arg(modelData.isDefault ? qsTr("；当前默认服务") : "")
                    text: modelData.name + " · "
                          + dialog.capabilityLabel(modelData.capability)
                          + (modelData.networkScope === "local" ? qsTr(" · 本地") : qsTr(" · 外部"))
                          + (modelData.isDefault ? qsTr(" · 默认") : "")
                    onClicked: dialog.loadProfile(modelData)
                }
            }

            Button {
                objectName: "newAiServiceProfileButton"
                text: qsTr("新增服务")
                Layout.fillWidth: true
                onClicked: dialog.clearForm()
            }
        }

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: "#3A3D42"
        }

        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            contentHeight: formColumn.implicitHeight
            clip: true
            ScrollBar.vertical: ScrollBar {}

            ColumnLayout {
                id: formColumn
                width: parent.width
                spacing: 10

                Text {
                    text: dialog.selectedProfileId.length > 0
                          ? qsTr("编辑服务") : qsTr("新增服务")
                    color: "#ECEDEF"
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }

                Label {
                    text: qsTr("服务名称")
                    color: "#A5A8AE"
                }
                TextField {
                    id: serviceNameField
                    objectName: "aiServiceNameField"
                    Accessible.name: qsTr("服务名称")
                    Layout.fillWidth: true
                    placeholderText: qsTr("例如：本地文本模型")
                    selectByMouse: true
                }

                Label {
                    text: qsTr("服务能力")
                    color: "#A5A8AE"
                }
                ComboBox {
                    id: capabilityBox
                    objectName: "aiServiceCapabilityBox"
                    Accessible.name: qsTr("服务能力")
                    Layout.fillWidth: true
                    model: [qsTr("文本生成"), qsTr("图片生成"), qsTr("视频生成")]
                }

                Label {
                    text: qsTr("兼容协议")
                    color: "#A5A8AE"
                }
                TextField {
                    Accessible.name: qsTr("服务协议状态，只读")
                    Layout.fillWidth: true
                    text: capabilityBox.currentIndex === 2
                              ? qsTr("视频接口（尚未选定或核验）")
                              : qsTr("OpenAI 兼容接口")
                    readOnly: true
                }

                Label {
                    text: qsTr("服务地址")
                    color: "#A5A8AE"
                }
                TextField {
                    id: endpointField
                    objectName: "aiServiceEndpointField"
                    Accessible.name: qsTr("服务地址")
                    Layout.fillWidth: true
                    placeholderText: qsTr("本地示例：http://127.0.0.1:11434/v1")
                    selectByMouse: true
                }

                Label {
                    text: qsTr("模型标识")
                    color: "#A5A8AE"
                }
                TextField {
                    id: modelField
                    objectName: "aiServiceModelField"
                    Accessible.name: qsTr("模型标识")
                    Layout.fillWidth: true
                    placeholderText: qsTr("填写服务要求的模型名称")
                    selectByMouse: true
                }

                Label {
                    id: apiKeyLabel
                    text: qsTr("API 密钥（可选）")
                    color: "#A5A8AE"
                    Accessible.name: qsTr("API 密钥（可选）")
                    Accessible.labelFor: apiKeyField
                }
                TextField {
                    id: apiKeyField
                    objectName: "aiServiceApiKeyField"
                    Accessible.name: qsTr("API 密钥")
                    Accessible.description: qsTr("密码输入；内容不会回显或由辅助技术读取")
                    Accessible.labelledBy: apiKeyLabel
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    placeholderText: dialog.settingsController.hasCredential(
                                         dialog.selectedProfileId)
                                     ? qsTr("已保存密钥；留空表示不更改")
                                     : qsTr("密钥保存在 Windows 凭据管理器")
                    selectByMouse: true
                }

                Button {
                    visible: dialog.selectedProfileId.length > 0
                             && dialog.settingsController.hasCredential(
                                    dialog.selectedProfileId)
                    text: qsTr("删除已保存的密钥")
                    onClicked: dialog.settingsController.removeCredential(
                                   dialog.selectedProfileId)
                }

                Label {
                    text: qsTr("数据处理说明")
                    color: "#A5A8AE"
                }
                TextArea {
                    id: handlingNoteField
                    objectName: "aiServiceHandlingNoteField"
                    Accessible.name: qsTr("数据处理说明，将在外部服务任务确认前展示")
                    Keys.priority: Keys.BeforeItem
                    Keys.onTabPressed: event => { FocusNavigation.advance(this, true); event.accepted = true }
                    Keys.onBacktabPressed: event => { FocusNavigation.advance(this, false); event.accepted = true }
                    Layout.fillWidth: true
                    Layout.preferredHeight: 82
                    wrapMode: TextEdit.WordWrap
                    placeholderText: qsTr("未知信息请明确写为未知。")
                    selectByMouse: true
                }

                Label {
                    text: qsTr("服务资料（未知项目留空）")
                    color: "#ECEDEF"; font.bold: true
                }
                Repeater {
                    model: dialog.disclosureFields
                    ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label { text: parent.modelData.label; color: "#A5A8AE" }
                        TextField {
                            Layout.fillWidth: true; objectName: "serviceDisclosure_" + parent.modelData.key
                            Accessible.name: parent.modelData.label; placeholderText: qsTr("未知")
                            text: dialog.disclosureDraft[parent.modelData.key] || ""; maximumLength: 8000
                            onTextEdited: { var next = Object.assign({}, dialog.disclosureDraft); next[parent.modelData.key] = text; dialog.disclosureDraft = next }
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#A5A8AE"
                    text: qsTr("资料由你登记，应用不独立验证服务承诺。撤销授权或清理本地记录不会删除服务端副本。变更资料后，外部服务授权及待发送预览需重新确认。")
                }
                Label {
                    visible: dialog.selectedProfileId.length > 0
                    Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: "#A5A8AE"
                    text: dialog.selectedProfile.dataHandlingSummary || ""
                    textFormat: Text.PlainText
                }
                Text {
                    visible: dialog.selectedProfileId.length > 0
                    Accessible.name: qsTr("服务授权状态")
                        + (dialog.selectedProfile.requiresAuthorization
                           ? (dialog.selectedProfile.authorized ? qsTr("：已授权") : qsTr("：尚未授权"))
                           : qsTr("：本机服务"))
                    Layout.fillWidth: true
                    text: dialog.selectedProfile.requiresAuthorization
                          ? (dialog.selectedProfile.authorized
                             ? qsTr("外部服务已授权。每次任务发送前仍会单独展示发送范围。")
                             : qsTr("外部服务尚未授权；首次使用前需要查看说明并确认。"))
                          : qsTr("这是本机回环服务，不会将输入发送到外部服务。")
                    color: dialog.selectedProfile.authorized ? "#A9D1B0" : "#A5A8AE"
                    wrapMode: Text.WordWrap
                    font.pixelSize: 12
                }

                Button {
                    objectName: "revokeAiServiceAuthorizationButton"
                    visible: !!dialog.selectedProfile.requiresAuthorization
                             && !!dialog.selectedProfile.authorized
                    text: qsTr("撤销此服务授权")
                    onClicked: dialog.settingsController.revokeServiceAuthorization(
                                   dialog.selectedProfileId)
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("本机回环地址按本地服务处理；其他地址按外部服务处理。外部服务必须使用 HTTPS。添加配置不会发送作品内容。")
                    color: "#A5A8AE"
                    wrapMode: Text.WordWrap
                    font.pixelSize: 12
                }

                Text {
                    visible: dialog.settingsController.errorMessage.length > 0
                    Accessible.name: qsTr("服务配置错误：") + dialog.settingsController.errorMessage
                    Layout.fillWidth: true
                    text: dialog.settingsController.errorMessage
                    color: "#F0C4C1"
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    Button {
                        objectName: "saveAiServiceProfileButton"
                        text: qsTr("保存配置")
                        highlighted: true
                        onClicked: {
                            const profileId = dialog.settingsController.upsertProfile({
                                id: dialog.selectedProfileId,
                                name: serviceNameField.text,
                                capability: ["text", "image", "video"][capabilityBox.currentIndex],
                                protocol: capabilityBox.currentIndex === 2
                                             ? "video_unverified" : "openai_compatible",
                                endpoint: endpointField.text,
                                model: modelField.text,
                                dataHandlingNote: handlingNoteField.text,
                                disclosure: dialog.disclosureDraft
                            })
                            if (profileId.length === 0)
                                return
                            dialog.selectedProfileId = profileId
                            if (apiKeyField.text.length > 0) {
                                if (!dialog.settingsController.saveCredential(
                                            profileId, apiKeyField.text))
                                    return
                                apiKeyField.clear()
                            }
                        }
                    }

                    Button {
                        objectName: "setDefaultAiServiceButton"
                        text: qsTr("设为此能力的默认服务")
                        enabled: dialog.selectedProfileId.length > 0
                        onClicked: dialog.settingsController.setDefaultService(
                                       ["text", "image", "video"][capabilityBox.currentIndex],
                                       dialog.selectedProfileId)
                    }

                    Button {
                        objectName: "removeAiServiceProfileButton"
                        visible: dialog.selectedProfileId.length > 0
                        text: qsTr("删除服务")
                        onClicked: removeServiceConfirmation.open()
                    }
                }
            }
        }
        }
    }

    Dialog {
        id: removeServiceConfirmation
        width: Math.min(440, dialog.width - 32)
        implicitHeight: 220
        modal: true
        title: qsTr("删除服务配置？")
        standardButtons: Dialog.Yes | Dialog.Cancel
        contentItem: Label {
            text: qsTr("此操作也会从 Windows 凭据管理器删除该服务保存的密钥。")
            wrapMode: Text.WordWrap
            color: "#ECEDEF"
        }
        onAccepted: {
            if (dialog.settingsController.removeProfile(dialog.selectedProfileId))
                dialog.clearForm()
        }
    }
}
