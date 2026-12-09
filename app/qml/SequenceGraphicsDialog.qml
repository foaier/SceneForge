import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation

Dialog {
    id: dialog; objectName: "sequenceGraphicsDialog"
    required property var projects
    property var baseline: ({})
    property var report: ({})
    property var organization: ({})
    property bool stale: false
    property string localError: ""
    property string clipId: ""
    property string positionMode: "frames"
    property var draftImage: ({})
    readonly property var currentTrack: (report.tracks || [])[trackChoice.currentIndex] || ({clips:[]})
    readonly property string groupImpact: relatedGroups(clipId ? [clipId] : [])
    readonly property string trackImpact: relatedGroups(currentTrack.clips.map(function(c) { return c.id }))
    readonly property bool editable: Boolean(report.ready) && !stale && !projects.audioIoBusy
    signal saved()
    signal inspectOrigin(string contentId)
    signal animationRequested(var baseline, string contentId)
    title: qsTr("图片、标题与图形轨"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(820, parent.width - 32); height: Math.min(860, parent.height - 32)
    palette.window: "#27292D"; palette.windowText: "#ECEDEF"; palette.text: "#ECEDEF"
    palette.base: "#1E2023"; palette.button: "#303338"; palette.buttonText: "#ECEDEF"; palette.highlight: "#C49A57"
    background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
    function relatedGroups(ids) {
        return (organization.groups || []).filter(function(g) { return g.memberIds.some(function(id) { return ids.indexOf(id) >= 0 }) }).map(function(g) {
            return g.name + " · " + (g.uses || []).map(function(u) { return (u.episodeTitle || "") + " · " + (u.language || "") + " · " + u.versionName + " / " + u.groupName }).join("；")
        }).join("\n")
    }
    function showGraphics(value) { baseline = value; report = projects.editSequenceGraphics(value); organization = projects.editSequenceGroups(value); stale = !report.ready; localError = report.error || ""; trackChoice.currentIndex = (report.tracks || []).length ? 0 : -1; loadTrack(); open() }
    function showFinding(value, id) {
        showGraphics(value)
        var tracks = report.tracks || []
        var index = tracks.findIndex(function(track) { return (track.clips || []).some(function(clip) { return clip.id === id }) })
        if (index < 0) { localError = qsTr("问题对应的图形片段已变化；请重新读取剪辑版本。"); return }
        trackChoice.currentIndex = index; loadTrack(); loadGraphic(id)
    }
    function loadTrack() { trackName.text = currentTrack.name || qsTr("图形 1"); trackVisible.checked = currentTrack.visible !== false; loadGraphic("") }
    function loadGraphic(id) {
        clipId = id; var c = currentTrack.clips.find(function(item) { return item.id === id }) || ({})
        graphicChoice.currentIndex = id ? currentTrack.clips.findIndex(function(item) { return item.id === id }) + 1 : 0
        graphicName.text = c.name || qsTr("标题 1"); kind.currentIndex = ["text", "rectangle", "ellipse", "image"].indexOf(c.kind || "text")
        draftImage = c.image || ({})
        imageChoice.currentIndex = (report.images || []).findIndex(function(item) { return item.referenceId === dialog.draftImage.referenceId && item.assetId === dialog.draftImage.assetId && item.sha256 === dialog.draftImage.sha256 })
        assumeSrgb.checked = Boolean(draftImage.allowUntaggedSRgb); opacity.text = String(draftImage.opacity === undefined ? 1 : draftImage.opacity)
        first.text = String(c.firstFrame || 0); last.text = String(c.endFrame || 50); mode.currentIndex = 0; positionMode = "frames"
        caption.text = c.text || ""; color.text = c.color || "#FFFFFFFF"
        xPosition.text = String(c.x === undefined ? .1 : c.x); yPosition.text = String(c.y === undefined ? .1 : c.y)
        boxWidth.text = String(c.width === undefined ? .8 : c.width); boxHeight.text = String(c.height === undefined ? .2 : c.height)
        fontSize.text = String(c.fontSize || .08); bold.checked = Boolean(c.bold); align.currentIndex = ["left", "center", "right"].indexOf(c.alignment || "center")
        var family = c.fontFamily || "Microsoft YaHei", available = report.fonts || []
        fontChoice.model = family && available.indexOf(family) < 0 ? [family].concat(available) : available
        fontChoice.currentIndex = fontChoice.model.indexOf(family)
        if (fontChoice.currentIndex < 0 && fontChoice.count) fontChoice.currentIndex = 0
    }
    function refresh(keepDraft, id) {
        var trackId = currentTrack.id
        baseline = projects.editSequenceSnapshot(baseline.sequence.versionId); report = projects.editSequenceGraphics(baseline); stale = !report.ready; localError = report.error || ""
        organization = projects.editSequenceGroups(baseline)
        var tracks = report.tracks || []
        trackChoice.currentIndex = tracks.findIndex(function(t) { return t.id === trackId })
        if (trackChoice.currentIndex < 0 && tracks.length) trackChoice.currentIndex = tracks.length - 1
        if (!keepDraft) { loadTrack(); if (id) loadGraphic(id) }
    }
    function organize(action) { if (action) { refresh(true); saved() } else localError = projects.errorMessage }
    function switchMode() {
        var target = ["frames", "ndf", "df"][mode.currentIndex], rate = baseline.sequence.frameRate
        var a = projects.convertSequencePosition(first.text, rate.numerator, rate.denominator, positionMode, target)
        var b = projects.convertSequencePosition(last.text, rate.numerator, rate.denominator, positionMode, target)
        if (!a.ok || !b.ok) { localError = !a.ok ? a.error : b.error; mode.currentIndex = ["frames", "ndf", "df"].indexOf(positionMode); return }
        first.text = a.text; last.text = b.text; positionMode = target; localError = ""
    }
    function saveGraphic() {
        var textKind = kind.currentIndex === 0, priorId = clipId
        var values = {name:graphicName.text, kind:["text", "rectangle", "ellipse", "image"][kind.currentIndex], start:first.text, end:last.text, mode:positionMode,
            x:Number(xPosition.text), y:Number(yPosition.text), width:Number(boxWidth.text), height:Number(boxHeight.text), color:kind.currentIndex === 3 ? "#FFFFFFFF" : color.text,
            text:textKind ? caption.text : "", fontFamily:textKind ? fontChoice.currentText : "", fontSize:textKind ? Number(fontSize.text) : .08,
            bold:textKind && bold.checked, alignment:textKind ? ["left", "center", "right"][align.currentIndex] : "center"}
        if (kind.currentIndex === 3) values.image = {referenceId:draftImage.referenceId || "", assetId:draftImage.assetId || "", sha256:draftImage.sha256 || "",
            allowUntaggedSRgb:assumeSrgb.checked, opacity:Number(opacity.text)}
        if (!projects.saveEditSequenceGraphic(baseline, currentTrack.id, clipId, values)) { localError = projects.errorMessage; return }
        refresh(true); loadGraphic(priorId || currentTrack.clips[currentTrack.clips.length - 1].id); saved()
    }
    Connections { target: dialog.projects
        function onDraftChanged() { if (dialog.visible) dialog.stale = true }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() { if (dialog.visible && (dialog.baseline.root !== dialog.projects.currentProjectPath || dialog.baseline.projectId !== dialog.projects.currentProjectId)) dialog.close() }
    }
    Connections { target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    onClosed: removal.close()
    contentItem: ScrollView {
        id: scroll; contentWidth: availableWidth; clip: true
        ColumnLayout {
            width: scroll.availableWidth; spacing: 8
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("图形轨叠加在视频上，越靠后的轨道覆盖顺序越高。片段范围包含起点、不包含终点；隐藏轨道保留内容和时长。") }
            ComboBox { id: trackChoice; objectName: "graphicTrackChoice"; Layout.fillWidth: true; model: dialog.report.tracks || []; textRole: "name"; Accessible.name: qsTr("图形轨道"); onActivated: dialog.loadTrack() }
            Label { objectName: "graphicTrackImpact"; Layout.fillWidth: true; visible: dialog.trackImpact.length > 0; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("此轨道所含单元及关联版本：\n%1\n轨道组织只修改当前版本的此轨道，其他复用实例保留独立内容。").arg(dialog.trackImpact) }
            Label { text: qsTr("轨道名称") }
            TextField { id: trackName; objectName: "graphicTrackName"; Layout.fillWidth: true; Accessible.name: qsTr("图形轨名称"); placeholderText: Accessible.name }
            CheckBox { id: trackVisible; objectName: "graphicTrackVisible"; text: qsTr("显示此图形轨"); Accessible.name: text }
            Flow { Layout.fillWidth: true; spacing: 6
                Button { objectName: "addGraphicTrack"; text: qsTr("新增轨道"); enabled: dialog.editable; onClicked: {
                    if (dialog.projects.addEditSequenceTrack(dialog.baseline, "graphic", trackName.text)) { dialog.refresh(false); trackChoice.currentIndex = dialog.report.tracks.length - 1; dialog.loadTrack(); dialog.saved() }
                    else dialog.localError = dialog.projects.errorMessage
                } }
                Button { objectName: "saveGraphicTrack"; text: qsTr("保存轨道"); enabled: dialog.editable && Boolean(dialog.currentTrack.id); onClicked: dialog.organize(dialog.projects.changeEditSequenceTrack(dialog.baseline, dialog.currentTrack.id, trackName.text, trackVisible.checked, 0)) }
                Button { objectName: "raiseGraphicTrack"; text: qsTr("后移一层"); enabled: dialog.editable && trackChoice.currentIndex >= 0 && trackChoice.currentIndex + 1 < trackChoice.count; onClicked: dialog.organize(dialog.projects.changeEditSequenceTrack(dialog.baseline, dialog.currentTrack.id, trackName.text, trackVisible.checked, 1)) }
                Button { objectName: "lowerGraphicTrack"; text: qsTr("前移一层"); enabled: dialog.editable && trackChoice.currentIndex > 0; onClicked: dialog.organize(dialog.projects.changeEditSequenceTrack(dialog.baseline, dialog.currentTrack.id, trackName.text, trackVisible.checked, -1)) }
                Button { objectName: "removeGraphicTrack"; text: qsTr("删除轨道…"); enabled: dialog.editable && Boolean(dialog.currentTrack.id); onClicked: { removal.track = true; removal.open() } }
            }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("轨道组织立即保存，可撤销；未保存的内容草稿保留。选择其他轨道或片段会载入其内容。") }
            ComboBox { id: graphicChoice; objectName: "graphicClipChoice"; Layout.fillWidth: true; model: [{id:"",name:qsTr("新增图片、标题或形状")}].concat(dialog.currentTrack.clips); textRole: "name"; Accessible.name: qsTr("图片、标题或形状片段"); onActivated: dialog.loadGraphic(model[currentIndex].id) }
            Label { objectName: "graphicGroupImpact"; Layout.fillWidth: true; visible: dialog.groupImpact.length > 0; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: qsTr("此片段所属单元及关联版本：\n%1\n修改只作用于当前版本的此片段，其他复用实例保留独立内容。").arg(dialog.groupImpact) }
            Label { text: qsTr("内容名称") }
            TextField { id: graphicName; objectName: "graphicName"; Layout.fillWidth: true; Accessible.name: qsTr("图形片段名称"); placeholderText: Accessible.name }
            ComboBox { id: kind; objectName: "graphicKind"; Layout.fillWidth: true; model: [qsTr("标题文字"), qsTr("矩形"), qsTr("椭圆"), qsTr("静态图片")]; Accessible.name: qsTr("内容类型") }
            Label { visible: kind.currentIndex === 3; text: qsTr("选择作品中已登记的图片") }
            ComboBox { id: imageChoice; objectName: "graphicImageChoice"; Layout.fillWidth: true; visible: kind.currentIndex === 3
                model: dialog.report.images || []; textRole: "label"; Accessible.name: qsTr("静态图片来源"); currentIndex: -1
                onActivated: dialog.draftImage = model[currentIndex]
            }
            Label { Layout.fillWidth: true; visible: kind.currentIndex === 3; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: imageChoice.currentIndex >= 0 ? (imageChoice.model[imageChoice.currentIndex].detail || "")
                    : dialog.draftImage.assetId ? qsTr("原图片登记已变化或缺失，请查看来源并明确选择替代图片。") : qsTr("先在视觉参考中导入图片，再在这里明确选择。采用其他候选不会自动替换此片段。") }
            CheckBox { id: assumeSrgb; objectName: "graphicImageAssumeSrgb"; visible: kind.currentIndex === 3; text: qsTr("缺少有效色彩描述时，按 sRGB 解释"); Accessible.name: text }
            Label { visible: kind.currentIndex === 3; text: qsTr("图片不透明度（0–1）") }
            TextField { id: opacity; objectName: "graphicImageOpacity"; visible: kind.currentIndex === 3; Layout.fillWidth: true; Accessible.name: qsTr("图片不透明度"); text: "1" }
            Label { visible: kind.currentIndex === 3; Layout.fillWidth: true; wrapMode: Text.Wrap
                text: qsTr("图片在指定框内保持比例居中，保留透明区域，并按文件中的方向显示。已有色彩描述会转换到 sRGB；原图没有描述时，只有勾选上方选项才能预览。") }
            Button { objectName: "graphicInspectOrigin"; text: qsTr("查看此片段来源…"); enabled: dialog.editable && Boolean(dialog.clipId); onClicked: dialog.inspectOrigin(dialog.clipId) }
            ComboBox { id: mode; objectName: "graphicPositionMode"; Layout.fillWidth: true; model: [qsTr("帧数"), qsTr("NDF 时间码"), qsTr("DF 时间码")]; Accessible.name: qsTr("图形位置显示模式"); onActivated: dialog.switchMode() }
            Label { text: qsTr("起点（包含）") }
            TextField { id: first; objectName: "graphicFirst"; Layout.fillWidth: true; Accessible.name: qsTr("起点（包含）"); placeholderText: Accessible.name }
            Label { text: qsTr("终点（不包含）") }
            TextField { id: last; objectName: "graphicEnd"; Layout.fillWidth: true; Accessible.name: qsTr("终点（不包含）"); placeholderText: Accessible.name }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("位置、尺寸和字号按画幅比例填写，例如 0.1 表示 10%。位置可为 -2 到 2，宽高为 0.001 到 4；超出画面的部分裁切。颜色使用 #AARRGGBB，AA 为透明度。") }
            RowLayout { Layout.fillWidth: true
                ColumnLayout { Layout.fillWidth: true
                    Label { text: qsTr("水平位置比例") }
                    TextField { id: xPosition; objectName: "graphicX"; Layout.fillWidth: true; Accessible.name: qsTr("水平位置比例"); placeholderText: Accessible.name }
                }
                ColumnLayout { Layout.fillWidth: true
                    Label { text: qsTr("垂直位置比例") }
                    TextField { id: yPosition; objectName: "graphicY"; Layout.fillWidth: true; Accessible.name: qsTr("垂直位置比例"); placeholderText: Accessible.name }
                }
            }
            RowLayout { Layout.fillWidth: true
                ColumnLayout { Layout.fillWidth: true
                    Label { text: qsTr("宽度比例") }
                    TextField { id: boxWidth; objectName: "graphicWidth"; Layout.fillWidth: true; Accessible.name: qsTr("宽度比例"); placeholderText: Accessible.name }
                }
                ColumnLayout { Layout.fillWidth: true
                    Label { text: qsTr("高度比例") }
                    TextField { id: boxHeight; objectName: "graphicHeight"; Layout.fillWidth: true; Accessible.name: qsTr("高度比例"); placeholderText: Accessible.name }
                }
            }
            Label { visible: kind.currentIndex !== 3; text: qsTr("颜色（含透明度）") }
            TextField { id: color; objectName: "graphicColor"; visible: kind.currentIndex !== 3; Layout.fillWidth: true; Accessible.name: qsTr("图形颜色 #AARRGGBB"); placeholderText: Accessible.name }
            Label { visible: kind.currentIndex === 0; text: qsTr("标题正文") }
            TextArea { id: caption; objectName: "graphicText"; Layout.fillWidth: true; visible: kind.currentIndex === 0; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; Accessible.name: qsTr("标题正文"); placeholderText: Accessible.name }
            Label { visible: kind.currentIndex === 0; text: qsTr("字体") }
            ComboBox { id: fontChoice; objectName: "graphicFont"; Layout.fillWidth: true; visible: kind.currentIndex === 0; Accessible.name: qsTr("标题字体") }
            Label { visible: kind.currentIndex === 0; text: qsTr("字号占画面高度比例") }
            TextField { id: fontSize; objectName: "graphicFontSize"; Layout.fillWidth: true; visible: kind.currentIndex === 0; Accessible.name: qsTr("字号占画面高度比例"); placeholderText: Accessible.name }
            CheckBox { id: bold; objectName: "graphicBold"; visible: kind.currentIndex === 0; text: qsTr("粗体"); Accessible.name: text }
            ComboBox { id: align; objectName: "graphicAlignment"; Layout.fillWidth: true; visible: kind.currentIndex === 0; model: [qsTr("左对齐"), qsTr("居中"), qsTr("右对齐")]; Accessible.name: qsTr("标题水平对齐") }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("标题按纯文字绘制、自动换行，超出文本框时裁切。字体需在本机可用；跨机器时请检查字体和字形。保存基础内容后，可打开动画编辑位置、缩放、旋转和透明度。") }
            Button { objectName: "openGraphicAnimation"; text: qsTr("编辑已保存内容的动画…"); enabled: dialog.editable && Boolean(dialog.clipId)
                onClicked: dialog.animationRequested(dialog.baseline,dialog.clipId) }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: "#FFB4A9"; textFormat: Text.PlainText; text: dialog.stale ? qsTr("作品已变化，请重新读取。当前草稿尚未覆盖正式内容。") : dialog.localError }
        }
    }
    footer: DialogButtonBox {
        Button { objectName: "saveSequenceGraphic"; text: qsTr("保存内容"); enabled: dialog.editable && Boolean(dialog.currentTrack.id); onClicked: dialog.saveGraphic() }
        Button { objectName: "removeSequenceGraphic"; text: qsTr("删除内容…"); enabled: dialog.editable && Boolean(dialog.clipId); onClicked: { removal.track = false; removal.open() } }
        Button { objectName: "refreshSequenceGraphics"; text: qsTr("重新读取"); enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh(false) }
        Button { text: qsTr("关闭"); onClicked: dialog.close() }
    }
    Dialog {
        id: removal; objectName: "removeSequenceGraphicDialog"; property bool track: false
        parent: Overlay.overlay; anchors.centerIn: parent; modal: true; title: qsTr("删除图形内容"); palette: dialog.palette
        width: Math.min(450, parent.width - 32)
        background: Rectangle { color: "#27292D"; border.color: "#3A3D42"; radius: 8 }
        contentItem: Label { wrapMode: Text.Wrap; text: removal.track ? qsTr("删除此轨道及全部图形？其他版本保留，可从历史撤销。") : qsTr("删除此图形片段？其他版本保留，可从历史撤销。") }
        footer: DialogButtonBox {
            Button { text: qsTr("取消"); onClicked: removal.close() }
            Button { objectName: "confirmRemoveSequenceGraphic"; text: qsTr("删除"); enabled: dialog.editable; onClicked: {
                var ok = removal.track ? dialog.projects.removeEditSequenceTrack(dialog.baseline, dialog.currentTrack.id, true) : dialog.projects.removeEditSequenceClip(dialog.baseline, dialog.clipId, true)
                if (ok) { removal.close(); dialog.refresh(false); dialog.saved() } else dialog.localError = dialog.projects.errorMessage
            } }
        }
    }
}
