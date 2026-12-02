import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "documentImportPlanDialog"
    required property var importer
    signal planEdited()
    title: qsTr("作品与分集计划")
    modal: true
    focus: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(680, parent.width - 48)
    height: Math.min(550, parent.height - 48)
    standardButtons: Dialog.Close
    palette.windowText: "#ECEDEF"
    palette.text: "#ECEDEF"
    palette.base: "#1E2023"
    palette.button: "#303338"
    palette.buttonText: "#ECEDEF"
    palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    onOpened: {
        projectTitle.text = importer.target.projectTitle || ""
        if (importer.newProject) projectTitle.forceActiveFocus(Qt.PopupFocusReason)
        else existingEpisode.forceActiveFocus(Qt.PopupFocusReason)
    }
    contentItem: ColumnLayout {
        RowLayout {
            visible: dialog.importer.newProject
            Label { text: qsTr("作品名称") }
            TextField {
                id: projectTitle
                objectName: "importProjectTitle"
                Layout.fillWidth: true
                selectByMouse: true
                Accessible.name: qsTr("新作品名称")
                onTextEdited: dialog.importer.configureNewProject(text, dialog.importer.target.projectType)
            }
            ComboBox {
                objectName: "importProjectType"
                model: [qsTr("单集短片"), qsTr("多集短剧")]
                currentIndex: dialog.importer.target.projectType === "series" ? 1 : 0
                onActivated: {
                    dialog.importer.configureNewProject(projectTitle.text, currentIndex === 0 ? "single_short" : "series")
                    currentIndex = dialog.importer.target.projectType === "series" ? 1 : 0
                }
                Accessible.name: qsTr("新作品类型")
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("建议只依据独立的“第一集”或“Episode 1”等标题。标题前内容会保留为前置内容；请回到校正窗口逐段核对归属。已有剧集只追加内容；新增剧集在确认导入后才创建。移出计划不会删除原剧集。")
        }
        RowLayout {
            Button {
                objectName: "suggestImportEpisodes"
                text: qsTr("按集标题建议分集")
                enabled: dialog.importer.newProject || dialog.importer.target.projectType === "series"
                onClicked: { if (dialog.importer.suggestEpisodes()) dialog.planEdited() }
            }
            Button {
                objectName: "addImportEpisode"
                text: qsTr("手工添加一集")
                enabled: dialog.importer.newProject || dialog.importer.target.projectType === "series"
                onClicked: dialog.importer.addPlannedEpisode(qsTr("第 %1 集").arg(dialog.importer.episodePlan.length + 1))
            }
        }
        RowLayout {
            visible: !dialog.importer.newProject
            ComboBox {
                id: existingEpisode
                objectName: "existingImportEpisode"
                Layout.fillWidth: true
                model: dialog.importer.availableEpisodes
                textRole: "title"
                Accessible.name: qsTr("追加导入的已有剧集")
            }
            Button {
                objectName: "includeExistingImportEpisode"
                text: qsTr("加入目标集")
                enabled: existingEpisode.currentIndex >= 0
                onClicked: dialog.importer.includeExistingEpisode(existingEpisode.model[existingEpisode.currentIndex].id)
            }
            Button { text: qsTr("重新核对目标"); onClicked: dialog.importer.refreshPlannedTargets() }
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: dialog.importer.episodePlan
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                width: list.width
                TextField {
                    Layout.fillWidth: true
                    text: modelData.title
                    readOnly: !modelData.new
                    selectByMouse: true
                    Accessible.name: qsTr("计划中的剧集名称")
                    onEditingFinished: dialog.importer.renamePlannedEpisode(modelData.id, text)
                }
                Button {
                    text: qsTr("移出计划")
                    enabled: dialog.importer.episodePlan.length > 1
                    onClicked: dialog.importer.removePlannedEpisode(modelData.id)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.importer.errorMessage
            color: "#F0B58A"
            wrapMode: Text.Wrap
        }
    }
}
