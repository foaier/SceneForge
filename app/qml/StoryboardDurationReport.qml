import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

ColumnLayout {
    id: report
    required property var reportData
    spacing: 8
    visible: reportData.episodes !== undefined
    Label {
        objectName: "storyboardReportScope"
        Layout.fillWidth: true
        text: qsTr("分镜检查结果 · %1").arg((report.reportData.scope || {}).title || "")
        color: Theme.text
        font.pixelSize: 15
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }
    Label {
        Layout.fillWidth: true
        text: report.reportData.basis || ""
        color: Theme.secondary
        wrapMode: Text.Wrap
    }
    Repeater {
        model: report.reportData.episodes || []
        delegate: ColumnLayout {
            id: episodeRow
            required property var modelData
            Layout.fillWidth: true
            spacing: 5
            Label {
                objectName: "storyboardEpisode_" + episodeRow.modelData.id
                Layout.fillWidth: true
                text: !episodeRow.modelData.summaryAvailable ? episodeRow.modelData.title
                    : episodeRow.modelData.title + "：" + episodeRow.modelData.display
                    + qsTr("\n目标：%1；%2").arg(episodeRow.modelData.targetText || qsTr("待决定"))
                        .arg(episodeRow.modelData.comparison)
                    + (episodeRow.modelData.unlinkedShotCount > 0
                        ? qsTr("\n其中 %1 个镜头未关联有效场次，仍计入本集。").arg(episodeRow.modelData.unlinkedShotCount) : "")
                color: Theme.accent
                wrapMode: Text.Wrap
            }
            Repeater {
                model: episodeRow.modelData.scenes
                delegate: Label {
                    required property var modelData
                    objectName: "storyboardScene_" + modelData.id
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    text: modelData.title + "：" + modelData.display
                        + qsTr("\n目标：%1；%2").arg(modelData.targetText || qsTr("待决定")).arg(modelData.comparison)
                    color: Theme.secondary
                    wrapMode: Text.Wrap
                }
            }
            Repeater {
                model: episodeRow.modelData.shots || []
                delegate: Label {
                    required property var modelData
                    objectName: "storyboardShot_" + modelData.id
                    Layout.fillWidth: true
                    text: modelData.title + "：" + modelData.display
                    color: Theme.secondary
                    wrapMode: Text.Wrap
                }
            }
        }
    }
}
