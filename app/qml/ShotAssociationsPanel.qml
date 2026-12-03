import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 只呈现并维护镜头到剧本文本及创作圣经的稳定身份关联。
ColumnLayout {
    id: panel
    required property var projects
    required property var shot
    required property var scriptBlockTypes
    required property var bibleTypes
    required property var bibleCertaintyStatuses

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

    Label {
        text: qsTr("关联剧本段落（对白、旁白、音效和音乐等文字来源）")
        color: "#A5A8AE"
        font.pixelSize: 12
        wrapMode: Text.Wrap
        Accessible.name: text
    }
    Label {
        visible: panel.projects.scriptBlocks.length === 0
        text: qsTr("暂无结构化剧本段落；可先在剧本中建立段落，再关联到镜头。")
        color: "#A5A8AE"
        wrapMode: Text.Wrap
    }
    Flow {
        Layout.fillWidth: true
        Repeater {
            model: panel.projects.scriptBlocks
            delegate: CheckBox {
                required property var modelData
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
        color: "#A5A8AE"
        font.pixelSize: 12
        Accessible.name: text
    }
    Label {
        visible: panel.projects.bibleItems.length === 0
        text: qsTr("暂无创作圣经设定；现有设定可在这里按名称和类别关联。")
        color: "#A5A8AE"
        wrapMode: Text.Wrap
    }
    Flow {
        Layout.fillWidth: true
        Repeater {
            model: panel.projects.bibleItems
            delegate: CheckBox {
                required property var modelData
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
        objectName: "shotAssociationsDownstreamNote"
        Layout.fillWidth: true
        text: qsTr("对白、旁白、音效和音乐在本阶段关联剧本原文；独立声音与字幕素材由后续能力管理。")
        color: "#A5A8AE"
        font.pixelSize: 11
        wrapMode: Text.Wrap
    }
}
