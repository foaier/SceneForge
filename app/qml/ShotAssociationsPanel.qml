import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "Forge"

// 只呈现并维护镜头到剧本、创作设定、视觉参考和本地媒体文件的稳定身份关联。
ColumnLayout {
    id: panel
    objectName: "shotAssociationsPanel_" + shot.id
    required property var projects
    required property var shot
    required property var scriptBlockTypes
    required property var bibleTypes
    required property var bibleCertaintyStatuses
    property string pendingMediaType: ""
    property string pendingMediaUsage: ""
    property var pendingAudioUsages: ({})
    readonly property var audioUsageOptions: [
        { key: "dialogue", label: qsTr("对白") },
        { key: "narration", label: qsTr("旁白") },
        { key: "sound_effect", label: qsTr("音效") },
        { key: "music", label: qsTr("音乐") },
        { key: "ambience", label: qsTr("环境声") },
        { key: "audio_other", label: qsTr("其他声音") }
    ]

    component AssociationChoice: CheckBox {
        id: choice
        contentItem: Label {
            readonly property real indicatorSpace: choice.indicator.width + choice.spacing
            leftPadding: choice.mirrored ? 0 : indicatorSpace
            rightPadding: choice.mirrored ? indicatorSpace : 0
            text: choice.text
            font: choice.font
            color: choice.enabled ? Theme.text : Theme.disabled
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            verticalAlignment: Text.AlignVCenter
        }
    }

    function scriptTypeLabel(type) {
        var entry = scriptBlockTypes.find(item => item.key === type)
        return entry ? entry.label : type
    }
    function bibleTypeLabel(type) {
        var entry = bibleTypes.find(item => item.key === type)
        return entry ? entry.label : type
    }
    function certaintyLabel(status) {
        var entry = bibleCertaintyStatuses.find(item => item.key === status)
        return entry ? entry.label : status
    }
    function sceneLabel(sceneId) {
        if (!sceneId) return qsTr("未关联场次")
        var scene = projects.scenes.find(item => item.id === sceneId)
        return scene ? qsTr("场次 %1 · %2").arg(scene.sortOrder + 1).arg(scene.title)
                      : qsTr("场次已移除")
    }
    function scriptExcerpt(text) {
        var normalized = (text || "").replace(/\s+/g, " ").trim()
        return normalized.length > 72 ? normalized.slice(0, 72) + "…" : normalized
    }
    function bibleDescription(item) {
        var description = (item.description || "").trim()
        var certainty = item.certaintyStatus || "provisional"
        var result = description.length > 0
            ? qsTr("设定说明：%1。确定性：%2").arg(description).arg(certaintyLabel(certainty))
            : qsTr("尚无文字说明。确定性：%1").arg(certaintyLabel(certainty))
        var sourceLabels = (item.references || []).map(reference =>
            [reference.source, reference.purpose].filter(value => value).join("："))
            .filter(value => value)
        if (sourceLabels.length > 0)
            result += qsTr("。资料来源：%1").arg(sourceLabels.join("；"))
        return result
    }
    function defaultMediaUsage(mediaType) {
        if (mediaType === "video") return "picture"
        if (mediaType === "subtitle") return "subtitle"
        return "audio_other"
    }
    function mediaTypeLabel(mediaType) {
        return mediaType === "video" ? qsTr("视频")
            : mediaType === "audio" ? qsTr("声音") : qsTr("字幕")
    }
    function audioUsageIndex(assetId) {
        const usage = selectedAudioUsage(assetId)
        return audioUsageOptionIndex(usage)
    }
    function selectedAudioUsage(assetId) {
        if (pendingAudioUsages[assetId]) return pendingAudioUsages[assetId]
        const relation = (shot.mediaAssets || []).find(item => item.assetId === assetId)
        if (relation) return relation.usage
        return defaultMediaUsage("audio")
    }
    function audioUsageOptionIndex(usage) {
        const index = audioUsageOptions.findIndex(item => item.key === usage)
        return Math.max(0, index)
    }
    function openMediaImport(mediaType, usage) {
        pendingMediaType = mediaType
        pendingMediaUsage = usage
        mediaFileDialog.nameFilters = mediaType === "video"
            ? [qsTr("视频素材 (*.mp4 *.mov *.m4v *.mkv)")]
            : mediaType === "audio"
                ? [qsTr("声音素材 (*.wav *.mp3 *.m4a *.aac)")]
                : [qsTr("字幕文件 (*.srt *.vtt)")]
        mediaFileDialog.open()
    }

    Label {
        text: qsTr("关联剧本段落（对白、旁白、音效和音乐等文字来源）")
        color: Theme.secondary
        font.pixelSize: 12
        wrapMode: Text.Wrap
        Accessible.name: text
    }
    Label {
        visible: panel.projects.scriptBlocks.length === 0
        text: qsTr("暂无结构化剧本段落；可先在剧本中建立段落，再关联到镜头。")
        color: Theme.secondary
        wrapMode: Text.Wrap
    }
    Flow {
        Layout.fillWidth: true
        Repeater {
            model: panel.projects.scriptBlocks
            delegate: AssociationChoice {
                required property var modelData
                width: Math.min(implicitWidth, panel.width)
                readonly property string sourceLocation: panel.sceneLabel(modelData.sceneId)
                objectName: "shotScriptBlockLink_" + panel.shot.id + "_" + modelData.id
                text: qsTr("第%1段 · %2 · %3")
                    .arg(modelData.sortOrder + 1)
                    .arg(panel.scriptTypeLabel(modelData.blockType))
                    .arg(panel.scriptExcerpt(modelData.text) || qsTr("空段落"))
                Accessible.name: qsTr("%1关联剧本第%2段：%3")
                    .arg(panel.shot.title)
                    .arg(modelData.sortOrder + 1)
                    .arg(panel.scriptTypeLabel(modelData.blockType))
                Accessible.description: qsTr("来源：%1。剧本原文：%2")
                    .arg(sourceLocation)
                    .arg(modelData.text || qsTr("空段落"))
                checked: panel.shot.scriptBlockIds.includes(modelData.id)
                onToggled: panel.projects.setShotScriptBlock(panel.shot.id, modelData.id, checked)
            }
        }
    }

    Label {
        text: qsTr("关联角色、地点、道具等创作圣经设定")
        color: Theme.secondary
        font.pixelSize: 12
        Accessible.name: text
    }
    Label {
        visible: panel.projects.bibleItems.length === 0
        text: qsTr("暂无创作圣经设定；现有设定可在这里按名称和类别关联。")
        color: Theme.secondary
        wrapMode: Text.Wrap
    }
    Flow {
        Layout.fillWidth: true
        Repeater {
            model: panel.projects.bibleItems
            delegate: AssociationChoice {
                required property var modelData
                width: Math.min(implicitWidth, panel.width)
                objectName: "shotBibleItemLink_" + panel.shot.id + "_" + modelData.id
                text: qsTr("%1 · %2").arg(panel.bibleTypeLabel(modelData.itemType)).arg(modelData.name)
                Accessible.name: qsTr("%1关联创作圣经中的%2：%3")
                    .arg(panel.shot.title).arg(panel.bibleTypeLabel(modelData.itemType)).arg(modelData.name)
                Accessible.description: panel.bibleDescription(modelData)
                checked: panel.shot.bibleItemIds.includes(modelData.id)
                onToggled: panel.projects.setShotBibleReference(panel.shot.id, modelData.id, checked)
            }
        }
    }
    Label {
        text: qsTr("关联本地媒体文件（视频、声音、字幕）")
        color: Theme.secondary
        font.pixelSize: 12
        Accessible.name: text
    }
    RowLayout {
        Layout.fillWidth: true
        Button {
            objectName: "addShotVideoAsset"
            text: qsTr("添加视频")
            Accessible.name: qsTr("为%1添加本地视频素材").arg(panel.shot.title)
            onClicked: panel.openMediaImport("video", "picture")
        }
        ComboBox {
            id: audioUsage
            objectName: "shotAudioAssetUsage"
            model: panel.audioUsageOptions
            textRole: "label"
            valueRole: "key"
            currentIndex: 0
            Accessible.name: qsTr("新声音素材用途")
        }
        Button {
            objectName: "addShotAudioAsset"
            text: qsTr("添加声音")
            Accessible.name: qsTr("为%1添加本地声音素材").arg(panel.shot.title)
            onClicked: panel.openMediaImport("audio", audioUsage.currentValue)
        }
        Button {
            objectName: "addShotSubtitleAsset"
            text: qsTr("添加字幕")
            Accessible.name: qsTr("为%1添加本地字幕文件").arg(panel.shot.title)
            onClicked: panel.openMediaImport("subtitle", "subtitle")
        }
    }
    Label {
        Layout.fillWidth: true
        text: qsTr("导入后复制到作品并记录哈希；此处只维护素材关联，不探测编码、不播放或剪辑。")
        color: Theme.secondary
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }
    Flow {
        Layout.fillWidth: true
        Repeater {
            model: panel.projects.mediaAssets
            delegate: RowLayout {
                required property var modelData
                width: Math.min(implicitWidth, panel.width)
                spacing: 6
                AssociationChoice {
                    id: mediaLink
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    objectName: "shotMediaAssetLink_" + panel.shot.id + "_" + modelData.id
                    text: qsTr("%1 · %2 · %3")
                        .arg(panel.mediaTypeLabel(modelData.mediaType))
                        .arg(modelData.sourceName)
                        .arg(modelData.available ? qsTr("文件可用") : qsTr("文件缺失"))
                    Accessible.name: qsTr("%1关联%2素材：%3")
                        .arg(panel.shot.title)
                        .arg(panel.mediaTypeLabel(modelData.mediaType))
                        .arg(modelData.sourceName)
                    Accessible.description: qsTr("作品内路径：%1；已关联%2个镜头；权利状态：%3。媒体属性未经探测。")
                        .arg(modelData.relativePath)
                        .arg(modelData.linkedShotCount)
                        .arg(modelData.rightsStatus)
                    checked: (panel.shot.mediaAssets || []).some(item => item.assetId === modelData.id)
                    onToggled: {
                        const usage = modelData.mediaType === "audio"
                            ? panel.selectedAudioUsage(modelData.id)
                            : panel.defaultMediaUsage(modelData.mediaType)
                        if (modelData.mediaType === "audio") {
                            const usages = Object.assign({}, panel.pendingAudioUsages)
                            usages[modelData.id] = usage
                            panel.pendingAudioUsages = usages
                        }
                        panel.projects.setShotMediaAsset(panel.shot.id, modelData.id,
                                                         usage, checked)
                    }
                }
                ComboBox {
                    id: mediaUsage
                    objectName: "shotMediaAssetUsage_" + panel.shot.id + "_" + modelData.id
                    visible: modelData.mediaType === "audio"
                    model: panel.audioUsageOptions
                    textRole: "label"
                    valueRole: "key"
                    currentIndex: panel.audioUsageIndex(modelData.id)
                    Accessible.name: qsTr("%1中%2素材用途")
                        .arg(panel.shot.title).arg(modelData.sourceName)
                    onActivated: function(index) {
                        if (index < 0 || index >= panel.audioUsageOptions.length) return
                        const usage = panel.audioUsageOptions[index].key
                        const usages = Object.assign({}, panel.pendingAudioUsages)
                        usages[modelData.id] = usage
                        panel.pendingAudioUsages = usages
                        if (mediaLink.checked)
                            panel.projects.setShotMediaAsset(panel.shot.id, modelData.id,
                                                             usage, true)
                    }
                }
            }
        }
    }
    Label {
        objectName: "shotAssociationsDownstreamNote"
        Layout.fillWidth: true
        text: qsTr("同一视频、声音或字幕素材可关联多个镜头；取消勾选只解除当前镜头关系，不删除作品内文件。")
        color: Theme.secondary
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }
    FileDialog {
        id: mediaFileDialog
        objectName: "shotMediaFileDialog"
        fileMode: FileDialog.OpenFiles
        title: qsTr("选择媒体素材")
        onAccepted: panel.projects.importShotMediaAssets(
            panel.shot.id, panel.pendingMediaType, selectedFiles, panel.pendingMediaUsage)
    }
}
