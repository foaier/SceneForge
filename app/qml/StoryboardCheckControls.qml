import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: controls
    required property var projects
    property string scopeType: "project"
    property string selectedTargetId: ""
    readonly property string projectId: projects.currentProjectId
    readonly property string episodeId: projects.currentEpisodeId
    readonly property var scopeOptions: [
        {key: "project", title: qsTr("全作品分镜")},
        {key: "episode", title: qsTr("当前集分镜")},
        {key: "scene", title: qsTr("选定场次")},
        {key: "shot", title: qsTr("选定镜头")}
    ]
    readonly property var targetOptions: {
        const values = [{id: "", title: scopeType === "shot" ? qsTr("请选择镜头") : qsTr("请选择场次")}]
        const items = scopeType === "shot" ? projects.shots : projects.scenes
        for (const item of items) values.push({id: item.id,
            title: qsTr("%1 · %2").arg(item.sortOrder + 1).arg(item.title)})
        return values
    }
    readonly property bool needsTarget: scopeType === "scene" || scopeType === "shot"
    readonly property string targetId: scopeType === "episode" ? episodeId : needsTarget ? selectedTargetId : ""
    readonly property bool validTarget: scopeType === "project" || (scopeType === "episode" ? episodeId !== ""
        : selectedTargetId !== "" && targetOptions.some(item => item.id === selectedTargetId))
    onProjectIdChanged: { scopeType = "project"; selectedTargetId = "" }
    onEpisodeIdChanged: selectedTargetId = ""
    spacing: 8
    Label {
        Layout.fillWidth: true
        text: qsTr("单独检查分镜")
        color: Theme.text
        font.pixelSize: 14
    }
    RowLayout {
        Layout.fillWidth: true
        ComboBox {
            objectName: "storyboardCheckScope"
            Layout.preferredWidth: 170
            model: controls.scopeOptions
            textRole: "title"
            currentIndex: controls.scopeOptions.findIndex(item => item.key === controls.scopeType)
            Accessible.name: qsTr("分镜检查范围")
            onActivated: {
                controls.scopeType = controls.scopeOptions[currentIndex].key
                controls.selectedTargetId = ""
            }
        }
        ComboBox {
            objectName: "storyboardCheckTarget"
            Layout.fillWidth: true
            visible: controls.needsTarget
            model: controls.targetOptions
            textRole: "title"
            currentIndex: Math.max(0, controls.targetOptions.findIndex(item => item.id === controls.selectedTargetId))
            Accessible.name: controls.scopeType === "shot" ? qsTr("检查哪个镜头") : qsTr("检查哪个场次")
            onActivated: controls.selectedTargetId = controls.targetOptions[currentIndex].id
        }
        Label {
            Layout.fillWidth: true
            visible: !controls.needsTarget
            text: controls.scopeType === "episode" ? controls.projects.currentEpisodeTitle : qsTr("覆盖作品内所有剧集的分镜")
            color: Theme.secondary
            wrapMode: Text.Wrap
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: controls.needsTarget
                ? qsTr("从当前集选择目标；局部检查只报告所选范围。")
                : qsTr("检查镜头字段、明确关联与计划时长。")
            color: Theme.secondary
            wrapMode: Text.Wrap
        }
        Button {
            objectName: "runStoryboardCheck"
            text: qsTr("检查分镜")
            enabled: controls.projects.hasOpenProject && controls.validTarget
            onClicked: controls.projects.runStoryboardCheck(controls.projectId, controls.scopeType, controls.targetId)
        }
    }
}
