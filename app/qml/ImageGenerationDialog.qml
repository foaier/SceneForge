import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    required property var projectController
    required property var generationController
    required property var settingsController
    property string referenceId: ""
    property var reference: ({})
    property var selectedAssetIds: []
    property string promptText: ""
    property string chosenSize: "1024x1024"
    property int requestedCandidateCount: 2
    property bool includeReferenceDescription: true
    property bool includeRelatedScene: false
    property bool includeRelatedShots: false
    property bool includeRelatedScript: false
    property bool includeRelatedBible: false
    property string taskId: ""
    property bool reviewMode: false
    property var currentTask: ({})
    property bool completionNotified: false
    signal requestSettings()
    signal taskFinished(string taskId)

    objectName: "imageGenerationDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(720, parent.width - 32)
    height: Math.min(680, parent.height - 32)
    modal: true
    closePolicy: Popup.CloseOnEscape
    title: reviewMode ? qsTr("确认图片生成请求") : qsTr("生成视觉参考图片")
    palette.window: "#27292D"
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    palette.placeholderText: "#9EA2AA"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }

    property var availableProfiles: settingsController.profiles.filter(function(profile) {
        return profile.capability === "image"
    })
    property string chosenProfileId: settingsController.defaultImageServiceId
    property var taskManifest: currentTask.contextManifestJson
                               ? JSON.parse(currentTask.contextManifestJson) : ({})
    property var submittedSources: taskManifest.sourceManifest || []
    property var inputAssets: (reference.assets || []).filter(function(asset) {
        return asset.status === "candidate" || asset.status === "accepted"
    })

    function openForReference(id) {
        referenceId = id
        reference = projectController.visualReferenceSnapshot(id).reference || ({})
        selectedAssetIds = []
        taskId = ""
        currentTask = ({})
        reviewMode = false
        promptText = ""
        chosenProfileId = settingsController.defaultImageServiceId
        chosenSize = "1024x1024"
        requestedCandidateCount = 2
        includeReferenceDescription = true
        includeRelatedScene = !!reference.sceneId
        includeRelatedShots = false
        includeRelatedScript = false
        includeRelatedBible = false
        completionNotified = false
        open()
    }

    function openTaskPreview(id) {
        const task = projectController.aiTask(id)
        if (!task || task.operation !== "image_generate"
                || task.status !== "awaiting_confirmation") return
        referenceId = task.targetId
        reference = projectController.visualReferenceSnapshot(referenceId).reference || ({})
        selectedAssetIds = []
        taskId = id
        currentTask = task
        completionNotified = false
        reviewMode = true
        open()
    }

    function profileAt(index) {
        return index >= 0 && index < availableProfiles.length ? availableProfiles[index] : ({})
    }

    function canPreview() {
        const profile = profileAt(service.currentIndex)
        return promptText.trim().length > 0
                && profile.hasCredential === true
                && (profile.requiresAuthorization !== true || profile.authorized === true)
    }

    function toggleAsset(assetId, checked) {
        let ids = selectedAssetIds.slice()
        const index = ids.indexOf(assetId)
        if (checked && index < 0) ids.push(assetId)
        if (!checked && index >= 0) ids.splice(index, 1)
        selectedAssetIds = ids
        if (ids.length > 0) requestedCandidateCount = 1
    }

    function preparePreview() {
        if (!chosenProfileId) return
        const options = {
            includeDescription: includeReferenceDescription,
            includeScene: includeRelatedScene,
            includeShots: includeRelatedShots,
            includeScript: includeRelatedScript,
            includeBible: includeRelatedBible,
            assetIds: selectedAssetIds
        }
        const id = generationController.prepareTask(referenceId, promptText, chosenProfileId,
            chosenSize, requestedCandidateCount, options)
        if (id.length > 0) {
            taskId = id
            currentTask = projectController.aiTask(id)
            completionNotified = false
            reviewMode = true
        }
    }

    function abandonPreview() {
        if (taskId.length > 0) generationController.cancelTask(taskId)
        taskId = ""
        currentTask = ({})
        reviewMode = false
    }

    contentItem: StackLayout {
        currentIndex: root.reviewMode ? 1 : 0

        Item {
            ColumnLayout {
                anchors.fill: parent
                spacing: 10
                Label { Layout.fillWidth: true; text: qsTr("为当前视觉参考生成独立候选。原图不会被替换；采用候选前可继续比较和调整。"); wrapMode: Text.Wrap }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("图片服务") }
                    ComboBox {
                        id: service
                        objectName: "imageGenerationService"
                        Accessible.name: qsTr("图片生成服务")
                        Layout.fillWidth: true
                        model: root.availableProfiles
                        textRole: "name"
                        valueRole: "id"
                        currentIndex: Math.max(0, root.availableProfiles.findIndex(function(item) { return item.id === root.chosenProfileId }))
                        onActivated: root.chosenProfileId = currentValue
                    }
                    Button { visible: root.availableProfiles.length === 0; text: qsTr("添加图片服务"); onClicked: root.requestSettings() }
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.profileAt(service.currentIndex).id !== undefined
                    text: {
                        const p = root.profileAt(service.currentIndex)
                        if (!p.id) return ""
                        if (!p.hasCredential) return qsTr("该服务尚未配置凭据，当前不能生成。")
                        if (p.requiresAuthorization && !p.authorized) return qsTr("该外部服务尚未授权，当前不能发送请求。")
                        return (p.networkScope === "local" ? qsTr("本机服务") : qsTr("外部服务：%1").arg(p.endpoint))
                            + " · " + (p.dataHandlingNote || qsTr("数据处理方式未知"))
                    }
                    color: "#C5C7CB"
                    wrapMode: Text.Wrap
                }
                Label { text: qsTr("图片要求") }
                TextArea {
                    objectName: "imageGenerationPrompt"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 96
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    text: root.promptText
                    placeholderText: qsTr("描述主体、构图、服装、情绪、光线、色彩与画面风格。")
                    Accessible.name: qsTr("图片生成要求")
                    onTextChanged: root.promptText = text
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    CheckBox { objectName: "includeReferenceDescription"; text: qsTr("发送视觉参考说明与用途"); Accessible.name: qsTr("发送视觉参考说明与用途"); checked: root.includeReferenceDescription; onToggled: root.includeReferenceDescription = checked }
                    CheckBox { objectName: "includeRelatedScene"; text: qsTr("发送关联场次信息"); Accessible.name: qsTr("发送关联场次信息"); checked: root.includeRelatedScene; enabled: !!root.reference.sceneId; onToggled: root.includeRelatedScene = checked }
                    CheckBox { objectName: "includeRelatedShots"; text: qsTr("发送关联镜头设计"); Accessible.name: qsTr("发送关联镜头设计"); checked: root.includeRelatedShots; enabled: (root.reference.shotIds || []).length > 0; onToggled: root.includeRelatedShots = checked }
                    CheckBox { objectName: "includeRelatedScript"; text: qsTr("发送关联镜头/场次的剧本段落"); Accessible.name: qsTr("发送关联镜头或场次的剧本段落"); checked: root.includeRelatedScript; enabled: !!root.reference.sceneId || (root.reference.shotIds || []).length > 0; onToggled: root.includeRelatedScript = checked }
                    CheckBox { objectName: "includeRelatedBible"; text: qsTr("发送关联创作设定"); Accessible.name: qsTr("发送关联创作设定"); checked: root.includeRelatedBible; enabled: (root.reference.bibleItemIds || []).length > 0; onToggled: root.includeRelatedBible = checked }
                }
                Label { text: qsTr("选作图像参考的已有图片（可不选，最多 4 张）") }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 90
                    clip: true
                    ColumnLayout {
                        width: parent.width
                        Repeater {
                            id: inputAssetRepeater
                            objectName: "imageGenerationReferenceAssets"
                            model: root.inputAssets
                            delegate: CheckBox {
                                required property var modelData
                                objectName: "imageGenerationReferenceAsset_" + modelData.id
                                text: modelData.source + (modelData.status === "accepted" ? qsTr("（已采用）") : qsTr("（候选）"))
                                Accessible.name: qsTr("选作图像参考：%1（%2）")
                                    .arg(modelData.source)
                                    .arg(modelData.status === "accepted" ? qsTr("已采用") : qsTr("候选"))
                                checked: root.selectedAssetIds.indexOf(modelData.id) >= 0
                                enabled: checked || root.selectedAssetIds.length < 4
                                onToggled: root.toggleAsset(modelData.id, checked)
                            }
                        }
                        Label { visible: root.inputAssets.length === 0; text: qsTr("当前没有可用的已有图片。") }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("画幅") }
                    ComboBox { objectName: "imageGenerationSize"; Accessible.name: qsTr("图片画幅"); model: ["1024x1024", "1024x1536", "1536x1024"]; currentIndex: Math.max(0, ["1024x1024", "1024x1536", "1536x1024"].indexOf(root.chosenSize)); onActivated: root.chosenSize = currentValue }
                    Label { text: qsTr("候选数") }
                    ComboBox { objectName: "imageGenerationCandidateCount"; Accessible.name: qsTr("候选图片数量"); model: [1, 2, 3, 4]; currentIndex: root.selectedAssetIds.length > 0 ? 0 : root.requestedCandidateCount - 1; enabled: root.selectedAssetIds.length === 0; onActivated: root.requestedCandidateCount = Number(currentValue) }
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.selectedAssetIds.length > 0
                    text: qsTr("所选图像会发送给当前服务；使用图像输入时一次生成一张。")
                    color: "#E7BE7A"
                    wrapMode: Text.Wrap
                }
                Label { Layout.fillWidth: true; text: root.generationController.errorMessage; visible: text.length > 0; color: "#E48A82"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Button { text: qsTr("取消"); onClicked: root.close() }
                    Button {
                        objectName: "previewImageGenerationRequest"
                        text: qsTr("预览发送范围")
                        enabled: root.canPreview()
                        onClicked: root.preparePreview()
                    }
                }
            }
        }

        Item {
            ColumnLayout {
                anchors.fill: parent
                spacing: 10
                Label { Layout.fillWidth: true; text: qsTr("将向所选服务发送以下内容。确认后请求才会发出；候选保存后仍需你手动采用。"); wrapMode: Text.Wrap; color: "#E7BE7A" }
                Label { text: qsTr("数据来源") }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 108
                    clip: true
                    ColumnLayout {
                        width: parent.width
                        Repeater {
                            model: root.submittedSources
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Image {
                                    Layout.preferredWidth: 84
                                    Layout.preferredHeight: 56
                                    visible: modelData.type === "reference_image"
                                    source: visible ? root.projectController.visualImageUrl(root.referenceId, modelData.id) : ""
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    cache: false
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.type + " · " + modelData.label + " · " + modelData.id
                                    wrapMode: Text.Wrap
                                }
                            }
                        }
                        Label { visible: root.submittedSources.length === 0; text: qsTr("未选择作品资料或参考图片；仅发送下方要求。") }
                    }
                }
                Label { text: qsTr("图片服务会收到以下指令和用户内容") }
                TextArea {
                    objectName: "imageGenerationSystemPreview"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 68
                    readOnly: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    text: root.currentTask.systemInstruction || ""
                    Accessible.name: qsTr("发送给图片服务的生成指令")
                }
                Label { text: qsTr("用户要求和所选上下文") }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    TextArea {
                        objectName: "imageGenerationRequestPreview"
                        readOnly: true
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        text: root.currentTask.requestText || ""
                        Accessible.name: qsTr("发送给图片服务的完整请求内容")
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: {
                        const p = root.availableProfiles.find(function(item) { return item.id === root.currentTask.serviceId }) || ({})
                        const destination = p.networkScope === "local"
                            ? qsTr("发送至本机地址：%1").arg(p.endpoint || "")
                            : qsTr("发送至外部服务：%1").arg(p.endpoint || "")
                        return qsTr("服务：%1 · 模型：%2 · 画幅：%3")
                            .arg(p.name || "").arg(root.currentTask.model || "")
                            .replace("%3", root.taskManifest.size || "")
                            + " · " + qsTr("候选数：%1").arg(String(root.taskManifest.candidateCount || 1))
                            + "\n" + destination + "\n" + (p.dataHandlingNote || "")
                    }
                    wrapMode: Text.Wrap
                    color: "#C5C7CB"
                }
                Label { Layout.fillWidth: true; text: root.generationController.statusMessage; wrapMode: Text.Wrap }
                Label { Layout.fillWidth: true; text: root.generationController.errorMessage; visible: text.length > 0; color: "#E48A82"; wrapMode: Text.Wrap; textFormat: Text.PlainText }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Button { text: qsTr("返回修改"); onClicked: { root.abandonPreview(); root.reference = root.projectController.visualReferenceSnapshot(root.referenceId).reference || ({}) } }
                    Button { text: qsTr("放弃此请求"); onClicked: { root.abandonPreview(); root.close() } }
                    Button {
                        objectName: "confirmImageGeneration"
                        text: qsTr("确认发送")
                        enabled: root.currentTask.status === "awaiting_confirmation"
                        onClicked: if (root.generationController.submitPreparedTask(root.taskId)) {
                            root.close()
                        }
                    }
                }
            }
        }
    }

    Connections {
        target: projectController
        function onAiGenerationTasksChanged() {
            if (root.taskId.length > 0) {
                root.currentTask = projectController.aiTask(root.taskId)
                if (!root.completionNotified && root.currentTask.status === "succeeded") {
                    root.completionNotified = true
                    root.taskFinished(root.taskId)
                }
            }
        }
    }

    onClosed: {
        if (taskId.length > 0 && projectController.aiTask(taskId).status === "awaiting_confirmation")
            generationController.cancelTask(taskId)
    }
}
