import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: panel
    required property var projects
    property string versionTitle: ""
    property string errorText: ""
    property string previewVersionId: ""
    property var previewBaseline: ({})
    property var preview: ({})
    spacing: 8

    function showPreview(versionId) {
        previewVersionId = versionId
        previewBaseline = projects.storyboardVersionBaseline()
        preview = projects.previewStoryboardVersion(previewBaseline, versionId)
        errorText = ""
    }
    function reset() {
        versionTitle = ""
        errorText = ""
        previewVersionId = ""
        previewBaseline = ({})
        preview = ({})
    }
    function restore() {
        if (projects.restoreStoryboardVersion(previewBaseline, previewVersionId)) {
            preview = ({})
            previewVersionId = ""
            previewBaseline = ({})
            errorText = ""
        } else {
            errorText = projects.errorMessage
        }
    }

    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.border }
    Label { text: qsTr("分镜路线版本"); font.bold: true }
    Label {
        Layout.fillWidth: true
        text: qsTr("保存整集当前镜头顺序、设计、段落/设定关联和视觉参考镜头关联。恢复前会检查差异和关联，并自动保留当前路线。")
        wrapMode: Text.Wrap
        color: Theme.secondary
    }
    RowLayout {
        Layout.fillWidth: true
        TextField {
            objectName: "storyboardVersionTitle"
            Layout.fillWidth: true
            text: panel.versionTitle
            placeholderText: qsTr("路线名称，例如：悬疑版分镜")
            Accessible.name: qsTr("分镜路线版本名称")
            onTextEdited: panel.versionTitle = text
        }
        Button {
            objectName: "saveStoryboardVersion"
            text: qsTr("保存当前路线")
            onClicked: {
                var baseline = panel.projects.storyboardVersionBaseline()
                if (panel.projects.createStoryboardVersion(baseline, panel.versionTitle)) {
                    panel.versionTitle = ""
                    panel.errorText = ""
                } else panel.errorText = panel.projects.errorMessage
            }
        }
    }
    Label {
        visible: panel.projects.storyboardVersions.length === 0
        Layout.fillWidth: true
        text: qsTr("还没有保存的路线版本。")
        color: Theme.secondary
    }
    Repeater {
        id: versionRepeater
        objectName: "storyboardVersionList"
        model: panel.projects.storyboardVersions
        delegate: Rectangle {
            required property var modelData
            objectName: "storyboardVersion_" + modelData.id
            Layout.fillWidth: true
            implicitHeight: versionRow.implicitHeight + 14
            color: "#2C2E33"
            border.color: "#484B51"
            radius: 5
            RowLayout {
                id: versionRow
                anchors.fill: parent
                anchors.margins: 7
                ColumnLayout {
                    Layout.fillWidth: true
                    Label { text: modelData.summary; font.bold: true; Layout.fillWidth: true; elide: Text.ElideRight }
                    Label { text: modelData.createdAt; color: Theme.secondary; Layout.fillWidth: true; elide: Text.ElideRight }
                }
                Button {
                    objectName: "previewStoryboardVersion_" + modelData.id
                    text: qsTr("查看差异")
                    Accessible.name: qsTr("查看路线版本差异：%1").arg(modelData.summary)
                    onClicked: panel.showPreview(modelData.id)
                }
            }
        }
    }
    Rectangle {
        visible: panel.previewVersionId !== ""
        Layout.fillWidth: true
        implicitHeight: previewLayout.implicitHeight + 16
        color: "#303238"
        border.color: "#555960"
        radius: 5
        ColumnLayout {
            id: previewLayout
            anchors.fill: parent
            anchors.margins: 8
            Label {
                text: panel.preview.title ? qsTr("恢复预览：%1").arg(panel.preview.title) : qsTr("恢复预览")
                font.bold: true
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("新增镜头 %1 · 移除镜头 %2 · 内容变化 %3 · 视觉参考关联变化 %4")
                    .arg(panel.preview.addedCount || 0).arg(panel.preview.removedCount || 0)
                    .arg(panel.preview.changedCount || 0).arg(panel.preview.referenceChangeCount || 0)
                wrapMode: Text.Wrap
            }
            Repeater {
                model: panel.preview.blockedReasons || []
                delegate: Label {
                    required property var modelData
                    Layout.fillWidth: true
                    text: "• " + modelData
                    color: "#E2B079"
                    wrapMode: Text.Wrap
                }
            }
            Label {
                visible: panel.preview.canRestore === true
                Layout.fillWidth: true
                text: qsTr("当前路线会先自动保存为恢复前快照。恢复只替换镜头路线及其已有引用关系，不改剧本、设定正文或图片文件。")
                color: Theme.secondary
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    objectName: "restoreStoryboardVersion"
                    text: qsTr("恢复此路线")
                    enabled: panel.preview.canRestore === true
                    onClicked: panel.restore()
                }
                Button {
                    objectName: "closeStoryboardVersionPreview"
                    text: qsTr("关闭预览")
                    onClicked: { panel.preview = ({}); panel.previewVersionId = ""; panel.errorText = "" }
                }
            }
        }
    }
    Label {
        objectName: "storyboardVersionError"
        visible: panel.errorText !== ""
        Layout.fillWidth: true
        text: panel.errorText
        textFormat: Text.PlainText
        color: "#E2B079"
        wrapMode: Text.Wrap
    }
}
