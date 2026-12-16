import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceFormatDialog"
    required property var projects
    required property var inspector
    property var baseline: ({})
    property var review: ({})
    property var delivery: ({})
    property bool stale: false
    property string localError: ""
    signal saved()
    signal copied(string versionId)
    title: qsTr("剪辑版本规格")
    parent: Overlay.overlay; anchors.centerIn: parent; modal: true; focus: true
    width: Math.min(880, parent.width - 32); height: Math.min(850, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    palette.placeholderText: "#A5A8AE"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function invalidate() {
        review = {}; delivery = {}; if (confirm) confirm.checked = false; localError = ""
        if (inspector) inspector.reset()
    }
    function compareDelivery() {
        delivery = projects && review.ready ? inspector.compareDelivery(baseline, values(), deliveryPreset.currentValue) : ({})
    }
    function refreshDeliveryPresets(selectedId) {
        const available = inspector.deliveryPresets()
        deliveryPreset.model = available
        const index = available.findIndex(item => item.id === selectedId)
        deliveryPreset.currentIndex = index >= 0 ? index : 0
        compareDelivery()
    }
    function values() {
        return {width: widthField.text, height: heightField.text, rateNumerator: numerator.text,
            rateDenominator: denominator.text, channels: channels.currentIndex + 1}
    }
    function showFormat(value) {
        baseline = value; stale = false
        var sequence = baseline.sequence
        widthField.text = String(sequence.width); heightField.text = String(sequence.height)
        numerator.text = String(sequence.frameRate.numerator); denominator.text = String(sequence.frameRate.denominator)
        channels.currentIndex = (sequence.channels || 2) - 1; presets.currentIndex = 0; viewMode.currentIndex = 0
        copyFormat.checked = false; copyName.text = sequence.name + qsTr(" · 画幅副本")
        invalidate(); refreshDeliveryPresets(""); open()
    }
    onClosed: inspector.reset()
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) { dialog.stale = true; confirm.checked = false } }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close()
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    contentItem: ScrollView {
        id: scroll; contentWidth: availableWidth; clip: true
        ColumnLayout {
            width: scroll.availableWidth; spacing: 8
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("可修改当前版本，或建立独立画幅副本。先预览规格变化，建立后播放检查主体、字幕和图卡；可在“画面效果”中逐片段调整变换和裁切。尺寸与帧率不代表平台强制要求。") }
            CheckBox { id: copyFormat; objectName: "copySequenceWithFormat"; text: qsTr("建立独立画幅副本"); onCheckedChanged: dialog.invalidate() }
            TextField { id: copyName; objectName: "sequenceFormatCopyName"; visible: copyFormat.checked; Layout.fillWidth: true
                Accessible.name: qsTr("画幅副本名称"); placeholderText: Accessible.name; onTextEdited: dialog.invalidate() }
            ComboBox { id: presets; objectName: "sequenceFormatPreset"; Layout.fillWidth: true; textRole: "label"
                Accessible.name: qsTr("常用画面尺寸")
                model: [{label:qsTr("自定义尺寸"),w:0,h:0}, {label:qsTr("横屏 1920×1080"),w:1920,h:1080},
                    {label:qsTr("竖屏 1080×1920"),w:1080,h:1920}, {label:qsTr("方形 1080×1080"),w:1080,h:1080},
                    {label:qsTr("横屏 UHD 3840×2160"),w:3840,h:2160},
                    {label:qsTr("竖屏 2160×3840"),w:2160,h:3840}, {label:qsTr("方形 2160×2160"),w:2160,h:2160}]
                onActivated: { if (currentIndex) { widthField.text = String(model[currentIndex].w); heightField.text = String(model[currentIndex].h) }; dialog.invalidate() }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("宽度") }
                TextField { id: widthField; objectName: "sequenceFormatWidth"; Layout.fillWidth: true; Accessible.name: qsTr("版本画面宽度"); onTextChanged: dialog.invalidate() }
                Label { text: qsTr("高度") }
                TextField { id: heightField; objectName: "sequenceFormatHeight"; Layout.fillWidth: true; Accessible.name: qsTr("版本画面高度"); onTextChanged: dialog.invalidate() }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("宽高为 16–8192 的整数。画幅由宽高确定；实际预览和输出另有资源与格式限制。") }
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("帧率分子") }
                TextField { id: numerator; objectName: "sequenceFormatRateNumerator"; Layout.fillWidth: true; Accessible.name: qsTr("版本帧率分子"); onTextChanged: dialog.invalidate() }
                Label { text: qsTr("分母") }
                TextField { id: denominator; objectName: "sequenceFormatRateDenominator"; Layout.fillWidth: true; Accessible.name: qsTr("版本帧率分母"); onTextChanged: dialog.invalidate() }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("例如 25/1、24000/1001、30000/1001。更改帧率会先预览片段边界变化，不能用于直接改变素材速度。") }
            ComboBox { id: channels; objectName: "sequenceFormatChannels"; Layout.fillWidth: true
                model: [qsTr("单声道"), qsTr("立体声（左右双声道）")]; Accessible.name: qsTr("版本输出声道")
                onCurrentIndexChanged: dialog.invalidate() }
            Button { objectName: "previewSequenceFormat"; text: qsTr("预览规格变化"); enabled: !dialog.stale && !dialog.projects.audioIoBusy
                onClicked: { dialog.invalidate(); dialog.review = dialog.projects.previewEditSequenceFormat(dialog.baseline, dialog.values()); if (!dialog.review.ready) dialog.localError = dialog.review.error; dialog.compareDelivery() } }
            Label { Layout.fillWidth: true; visible: dialog.stale || dialog.localError.length > 0; color: "#FFB4A9"; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.stale ? qsTr("作品已变化，请关闭后重新打开。旧预览不会写入。") : dialog.localError }
            Label { Layout.fillWidth: true; visible: Boolean(dialog.review.ready); wrapMode: Text.Wrap
                text: qsTr("目标画幅 %1 · %2 项变化").arg(dialog.review.aspect || "").arg((dialog.review.changes || []).length) }
            Repeater { model: dialog.review.notices || []
                delegate: Label { required property string modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: modelData; color: "#E6BD74" } }
            RowLayout {
                Layout.fillWidth: true; visible: Boolean(dialog.review.ready)
                Button { objectName: "inspectSequenceFormatSources"; text: qsTr("核验素材实际规格")
                    enabled: !dialog.stale && !dialog.projects.audioIoBusy
                    onClicked: { dialog.inspector.start(dialog.baseline, dialog.values()); viewMode.currentIndex = 1 } }
                Button { objectName: "cancelSequenceFormatInspection"; text: qsTr("取消核验"); visible: dialog.inspector.busy
                    onClicked: dialog.inspector.cancel() }
            }
            Label { Layout.fillWidth: true; visible: dialog.inspector.message.length > 0; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: dialog.inspector.message + (dialog.inspector.checkedAt.length ? "\n" + qsTr("核验时间（UTC）：%1").arg(dialog.inspector.checkedAt) : "") }
            Label { Layout.fillWidth: true; visible: Boolean(dialog.review.ready); wrapMode: Text.Wrap
                text: dialog.delivery.status
                    ? dialog.delivery.status + "。" + dialog.delivery.note
                    : qsTr("目标交付参考：仅用于规格对照，不修改当前设置，也不代表平台强制要求。") }
            ComboBox { id: deliveryPreset; objectName: "sequenceDeliveryPreset"; Layout.fillWidth: true; visible: Boolean(dialog.review.ready)
                model: dialog.inspector.deliveryPresets(); textRole: "label"; valueRole: "id"; Accessible.name: qsTr("目标交付参考规格")
                onActivated: {
                    dialog.compareDelivery(); viewMode.currentIndex = 2
                    var item = model[currentIndex] || ({})
                    customPresetName.text = item.status === "user_custom" ? item.label : ""
                    customPresetRegion.text = item.region || ""; customPresetScene.text = item.scene || ""
                    customPresetContentType.text = item.contentType || ""
                    customDuration.text = ""; customFileSize.text = ""; customSafeArea.text = ""; customLabel.text = ""
                    for (var field of (item.fields || [])) if (field.category === "user_custom") {
                        if (field.key === "duration") customDuration.text = field.value
                        if (field.key === "fileSize") customFileSize.text = field.value
                        if (field.key === "subtitleSafeArea") customSafeArea.text = field.value
                        if (field.key === "aiLabel") customLabel.text = field.value
                    }
                } }
            GroupBox {
                Layout.fillWidth: true; visible: Boolean(dialog.review.ready)
                title: qsTr("自定义发布参考（不会伪装成平台要求）")
                ColumnLayout {
                    anchors.fill: parent
                    TextField { id: customPresetName; objectName: "customDeliveryPresetName"; Layout.fillWidth: true
                        Accessible.name: qsTr("自定义交付预设名称"); placeholderText: qsTr("名称，例如：客户交付") }
                    TextField { id: customPresetRegion; objectName: "customDeliveryPresetRegion"; Layout.fillWidth: true
                        Accessible.name: qsTr("适用地区"); placeholderText: qsTr("适用地区，例如：未指定") }
                    TextField { id: customPresetScene; objectName: "customDeliveryPresetScene"; Layout.fillWidth: true
                        Accessible.name: qsTr("适用场景"); placeholderText: qsTr("适用场景，例如：内部审片") }
                    TextField { id: customPresetContentType; objectName: "customDeliveryPresetContentType"; Layout.fillWidth: true
                        Accessible.name: qsTr("适用内容类型"); placeholderText: qsTr("适用内容类型") }
                    TextField { id: customDuration; objectName: "customDeliveryDuration"; Layout.fillWidth: true; maximumLength: 1000
                        Accessible.name: qsTr("自定义目标时长"); placeholderText: qsTr("目标时长，例如：不超过 60 秒（自定义）") }
                    TextField { id: customFileSize; objectName: "customDeliveryFileSize"; Layout.fillWidth: true; maximumLength: 1000
                        Accessible.name: qsTr("自定义文件大小"); placeholderText: qsTr("文件大小，例如：不超过 100 MiB（自定义）") }
                    TextField { id: customSafeArea; objectName: "customDeliverySafeArea"; Layout.fillWidth: true; maximumLength: 1000
                        Accessible.name: qsTr("自定义字幕安全区"); placeholderText: qsTr("字幕安全区，例如：底部留出 10%（自定义）") }
                    TextField { id: customLabel; objectName: "customDeliveryLabel"; Layout.fillWidth: true; maximumLength: 1000
                        Accessible.name: qsTr("自定义文件标识说明"); placeholderText: qsTr("文件标识说明（不改变规则适用性判断）") }
                    Button {
                        objectName: "importLegacyDeliveryPresets"; text: qsTr("导入旧版本机预设到当前作品")
                        Accessible.description: qsTr("合并旧版应用保存的预设，保留当前作品中同名标识的已有设置。")
                        onClicked: {
                            if (dialog.inspector.importLegacyDeliveryPresets()) dialog.refreshDeliveryPresets("")
                            else dialog.localError = qsTr("无法导入旧版预设，请确认作品可写。")
                        }
                    }
                    RowLayout {
                        Button {
                            objectName: "saveCustomDeliveryPreset"; text: qsTr("保存当前规格为自定义预设")
                            enabled: !dialog.stale && customPresetName.text.trim().length > 0 && customPresetRegion.text.trim().length > 0
                                && customPresetScene.text.trim().length > 0 && customPresetContentType.text.trim().length > 0
                            onClicked: {
                                var currentId = String(deliveryPreset.currentValue || "")
                                var format = dialog.values()
                                format.duration = customDuration.text; format.fileSize = customFileSize.text
                                format.subtitleSafeArea = customSafeArea.text; format.aiLabel = customLabel.text
                                var id = dialog.inspector.saveCustomDeliveryPreset(currentId.indexOf("custom-") === 0 ? currentId : "",
                                    customPresetName.text, format, customPresetRegion.text, customPresetScene.text, customPresetContentType.text)
                                if (!id) dialog.localError = qsTr("预设字段无效或无法保存，请检查尺寸、帧率、声道和适用信息。")
                                else { dialog.localError = ""; dialog.refreshDeliveryPresets(id); viewMode.currentIndex = 2 }
                            }
                        }
                        Button {
                            objectName: "disableDeliveryPreset"; text: qsTr("停用所选预设")
                            enabled: String(deliveryPreset.currentValue || "").length > 0
                            onClicked: {
                                if (dialog.inspector.setDeliveryPresetEnabled(String(deliveryPreset.currentValue), false))
                                    dialog.refreshDeliveryPresets("")
                                else dialog.localError = qsTr("无法停用所选预设。")
                            }
                        }
                        Button { objectName: "restoreDeliveryPresets"; text: qsTr("恢复已停用预设")
                            onClicked: { dialog.inspector.restoreDeliveryPresets(); dialog.refreshDeliveryPresets(String(deliveryPreset.currentValue || "")) } }
                    }
                }
            }
            ComboBox { id: viewMode; objectName: "sequenceFormatReviewMode"; Layout.fillWidth: true; visible: Boolean(dialog.review.ready)
                model: [qsTr("当前 → 调整后"), qsTr("素材 → 调整后"), qsTr("调整后 → 交付参考")]; Accessible.name: qsTr("规格预览内容") }
            ListView {
                id: changes; objectName: "sequenceFormatChanges"; Layout.fillWidth: true; Layout.preferredHeight: 220; clip: true
                visible: Boolean(dialog.review.ready); activeFocusOnTab: true; Accessible.name: qsTr("规格变化与来源对照列表")
                model: viewMode.currentIndex === 0 ? (dialog.review.changes || [])
                    : viewMode.currentIndex === 2 ? (dialog.delivery.rows || [])
                    : dialog.inspector.status === "completed" ? dialog.inspector.rows : (dialog.review.sources || [])
                ScrollBar.vertical: ScrollBar {}
                delegate: ItemDelegate {
                    required property var modelData
                    width: changes.width; height: detail.implicitHeight + 16
                    Accessible.name: detail.text
                    contentItem: Label { id: detail; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: viewMode.currentIndex === 0 ? modelData.field + "\n" + modelData.before + " → " + modelData.after
                            : viewMode.currentIndex === 2 ? modelData.field + "\n" + modelData.before + " → " + modelData.after + "\n" + modelData.impact
                            : modelData.label + "\n" + modelData.description }
                }
            }
            CheckBox { id: confirm; objectName: "confirmSequenceFormat"; Layout.fillWidth: true
                text: copyFormat.checked ? qsTr("已核对变化，确认建立独立画幅副本") : qsTr("已核对变化，确认修改当前版本"); Accessible.name: text
                enabled: !dialog.stale && Boolean(dialog.review.ready) && (copyFormat.checked || (dialog.review.changes || []).length > 0) }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "saveSequenceFormat"; text: qsTr("应用规格"); enabled: confirm.enabled && confirm.checked && !dialog.projects.audioIoBusy
            onClicked: {
                if (copyFormat.checked) {
                    const version = dialog.projects.copyEditSequenceWithFormat(dialog.baseline, copyName.text, dialog.values(), true)
                    if (version) { dialog.copied(version); dialog.close() }
                    else dialog.localError = dialog.projects.errorMessage
                } else if (dialog.projects.changeEditSequenceFormat(dialog.baseline, dialog.values(), true)) { dialog.saved(); dialog.close() }
                else dialog.localError = dialog.projects.errorMessage
            } }
        Button { text: qsTr("取消"); onClicked: dialog.close() }
    }
}
