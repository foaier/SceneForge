import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FocusNavigation.js" as FocusNavigation
import "Forge"

Dialog {
    id: dialog; objectName: "sequenceManagerDialog"
    required property var projects
    required property var sources
    required property var preview
    required property var inspector
    required property var capabilities
    required property var proxies
    required property var exporter
    required property var extraction
    property var processor
    property var baseline: ({})
    property var editHistory: ({})
    property var timing: ({})
    property string selectedVersion: ""
    property bool stale: false
    property string localError: ""
    property string reviewTargetTrackId: ""
    property string reviewTargetClipId: ""
    property double reviewTargetFrame: -1
    signal originRequested(var target, var returnTarget)
    readonly property var sequence: baseline.sequence || ({})
    readonly property bool editable: Boolean(sequence.versionId) && !stale && !projects.audioIoBusy
    readonly property var tracks: (sequence.videoTracks || []).map(function(t) { return {id:t.id, name:t.name, type:"video", enabled:t.visible, clips:t.clips} })
        .concat((sequence.audioTracks || []).map(function(t) { return {id:t.id, name:t.name, type:"audio", enabled:!t.muted, clips:t.clips} }))
    title: qsTr("多镜头剪辑版本")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(1160, parent.width - 32); height: Math.min(890, parent.height - 32)
    function refresh(version) {
        reviewTargetTrackId = ""; reviewTargetClipId = ""; reviewTargetFrame = -1
        if (version !== undefined) selectedVersion = version
        var list = projects.editSequences
        if (!list.some(function(s) { return s.versionId === selectedVersion })) selectedVersion = list.length ? list[0].versionId : ""
        baseline = projects.editSequenceSnapshot(selectedVersion); stale = false; localError = ""
        versions.model = list; versions.currentIndex = list.findIndex(function(s) { return s.versionId === dialog.selectedVersion })
        versionName.text = sequence.name || ""
        editHistory = sequence.versionId ? projects.editSequenceHistory(baseline) : ({})
        timing = sequence.versionId ? projects.editSequenceTiming(baseline) : ({})
        if (sequence.versionId && !editHistory.ready) localError = editHistory.error
    }
    function showManager(version) { refresh(version); open() }
    function showTrustLocation(version, frame) { refresh(version); open(); previewDialog.showPreview(baseline, frame || 0) }
    function showOrigins(version, contentId) { refresh(version); open(); originsDialog.showOrigins(baseline, contentId) }
    function applyEditResult(ok) { if (ok) refresh(); else localError = projects.errorMessage }
    function locateReviewTarget(trackId, clipId, mediaType, frame) {
        if (!Number.isFinite(frame) || Math.floor(frame) !== frame) return
        reviewTargetTrackId = trackId; reviewTargetClipId = clipId; reviewTargetFrame = frame
        localError = ""
    }
    function label(assetId) {
        var found = projects.mediaAssets.find(function(a) { return a.id === assetId })
        return found ? found.sourceName : qsTr("原素材登记缺失")
    }
    function durationSeconds() {
        return (timing.endSample || 0) / 48000
    }
    function clipStart(c, type) { return type === "video" ? c.startFrame * sequence.frameRate.denominator / sequence.frameRate.numerator : c.startSample / 48000 }
    function clipLength(c, type) { return type === "video" ? ((timing.videoLengths || {})[c.id] || 0) * sequence.frameRate.denominator / sequence.frameRate.numerator : ((timing.audioLengths || {})[c.id] || 0) / 48000 }
    onClosed: { sources.cancel(); clipEditor.close(); newVersion.close(); sourceDialog.close(); removeDialog.close(); previewDialog.close(); subtitleDialog.close(); subtitleStyleDialog.close(); historyDialog.close(); formatDialog.close(); annotationsDialog.close(); originsDialog.close(); groupsDialog.close(); graphicsDialog.close(); animationDialog.close(); audioAutomationDialog.close(); locksDialog.close(); moveDialog.close(); cutDialog.close(); assemblyDialog.close(); fineEditDialog.close(); effectsDialog.close(); retimeDialog.close(); transitionsDialog.close(); syncDialog.close(); multicamDialog.close(); productionDialog.close(); supportDialog.close(); proxyDialog.close(); exportDialog.close(); limitedSourceDialog.close(); sources.clearReview() }
    Connections {
        target: dialog.projects
        function onDraftChanged() { if (dialog.visible) dialog.stale = true }
        function onEpisodeChanged() { if (dialog.visible) dialog.close() }
        function onProjectChanged() {
            if (dialog.visible && (dialog.baseline.projectId !== dialog.projects.currentProjectId || dialog.baseline.root !== dialog.projects.currentProjectPath)) dialog.close()
        }
    }
    Connections {
        target: dialog.sources
        function onChanged() {
            if (!dialog.sources.busy && dialog.sources.status === "completed" && dialog.visible) dialog.refresh()
            else if (dialog.sources.status === "confirmation_required" && dialog.visible) limitedSourceDialog.showReview()
        }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() { if (dialog.opened) FocusNavigation.reveal(target.activeFocusItem) }
    }
    SequenceClipDialog { id: clipEditor; projects: dialog.projects; onSaved: dialog.refresh() }
    SequencePreviewDialog { id: previewDialog; projects: dialog.projects; preview: dialog.preview
        onSelectionRequested: function(groupId, cameraId, firstFrame, endFrame) { multicamDialog.chooseSelection(groupId, cameraId, firstFrame, endFrame) }
        onEditFindingRequested: function(trackId, clipId, mediaType, frame) {
            if (mediaType === "subtitle") { previewDialog.close(); subtitleStyleDialog.showEditor(dialog.baseline, clipId); return }
            if (mediaType === "graphic") { previewDialog.close(); graphicsDialog.showFinding(dialog.baseline, clipId); return }
            var tracks = mediaType === "video" ? dialog.sequence.videoTracks : dialog.sequence.audioTracks
            var track = tracks.find(function(item) { return item.id === trackId })
            var clip = track ? track.clips.find(function(item) { return item.id === clipId }) : null
            if (!clip) { dialog.localError = qsTr("问题对应的轨道片段已变化；请重新读取剪辑版本。"); return }
            previewDialog.close(); clipEditor.showClip(dialog.baseline, clip, mediaType, frame, track.name)
        }
        onLocateMissingMediaRequested: function(trackId, clipId, mediaType, frame) {
            var tracks = mediaType === "video" ? dialog.sequence.videoTracks : dialog.sequence.audioTracks
            var track = tracks.find(function(item) { return item.id === trackId })
            var clip = track ? track.clips.find(function(item) { return item.id === clipId }) : null
            if (!clip) { dialog.localError = qsTr("缺失素材对应的轨道片段已变化；请重新读取剪辑版本。"); return }
            dialog.locateReviewTarget(trackId, clipId, mediaType, frame)
        } }
    SequenceSubtitleDialog { id: subtitleDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onEditStyle: function(baseline, bindingId) { subtitleStyleDialog.showEditor(baseline, bindingId) }
        onInspectOrigin: function(contentId) { subtitleDialog.close(); originsDialog.showOrigins(dialog.baseline, contentId) } }
    SequenceSubtitleStyleDialog { id: subtitleStyleDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onPlaybackRequested: function(baseline, frame) { previewDialog.showPreview(baseline, frame) } }
    SequenceHistoryDialog { id: historyDialog; projects: dialog.projects; onRestored: dialog.refresh() }
    SequenceFormatDialog { id: formatDialog; projects: dialog.projects; inspector: dialog.inspector; onSaved: dialog.refresh()
        onCopied: function(versionId) { dialog.refresh(versionId) } }
    MediaSupportDialog { id: supportDialog; projects: dialog.projects; capabilities: dialog.capabilities; extraction: dialog.extraction; processor: dialog.processor }
    VideoProxyDialog { id: proxyDialog; projects: dialog.projects; proxies: dialog.proxies }
    SequenceExportDialog { id: exportDialog; projects: dialog.projects; exporter: dialog.exporter
        onLocateDeliveryFinding: function(snapshot, frame, objectId) {
            exportDialog.close()
            previewDialog.showPreview(snapshot, frame)
        }
    }
    SequenceLimitedSourceDialog { id: limitedSourceDialog; sources: dialog.sources }
    SequenceAnnotationsDialog { id: annotationsDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onLocateRequested: function(snapshot, frame) { previewDialog.showPreview(snapshot, frame) } }
    SequenceOriginsDialog { id: originsDialog; projects: dialog.projects
        onNavigateRequested: function(target) {
            var back = {projectId:dialog.baseline.projectId, root:dialog.baseline.root, episodeId:dialog.sequence.episodeId,
                versionId:dialog.sequence.versionId, contentId:originsDialog.contentId}
            dialog.close(); dialog.originRequested(target, back)
        } }
    SequenceGroupsDialog { id: groupsDialog; projects: dialog.projects; onSaved: dialog.refresh() }
    SequenceLocksDialog { id: locksDialog; projects: dialog.projects; onSaved: dialog.refresh() }
    SequenceMoveDialog { id: moveDialog; projects: dialog.projects; onSaved: dialog.refresh() }
    SequenceSyncDialog { id: syncDialog; projects: dialog.projects; onSaved: dialog.refresh() }
    SequenceMulticamDialog { id: multicamDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onPlaybackRequested: function(baseline, groupId, firstFrame, endFrame) { previewDialog.showPreview(baseline, firstFrame, groupId, endFrame) } }
    SequenceProductionDialog { id: productionDialog; projects: dialog.projects; onSaved: dialog.refresh() }
    SequenceCutDialog { id: cutDialog; projects: dialog.projects; onSaved: dialog.refresh() }
    SequenceAssemblyDialog { id: assemblyDialog; projects: dialog.projects; onSaved: dialog.refresh() }
    SequenceFineEditDialog { id: fineEditDialog; projects: dialog.projects; onSaved: dialog.refresh() }
    SequenceVideoEffectsDialog { id: effectsDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onPlaybackRequested: function(baseline) { previewDialog.showPreview(baseline, 0) } }
    SequenceVideoRetimeDialog { id: retimeDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onPreviewRequested: function(snapshot) { previewDialog.showPreview(snapshot, 0) } }
    SequenceVideoTransitionsDialog { id: transitionsDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onPreviewRequested: function(snapshot) { previewDialog.showPreview(snapshot, 0) } }
    SequenceGraphicsDialog { id: graphicsDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onAnimationRequested: function(baseline, contentId) { animationDialog.showEditor(baseline, contentId) }
        onInspectOrigin: function(contentId) { graphicsDialog.close(); originsDialog.showOrigins(dialog.baseline, contentId) } }
    GraphicAnimationDialog { id: animationDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onPlaybackRequested: function(baseline, frame) { previewDialog.showPreview(baseline, frame) } }
    SequenceAudioAutomationDialog { id: audioAutomationDialog; projects: dialog.projects; onSaved: dialog.refresh()
        onPlaybackRequested: function(baseline) { previewDialog.showPreview(baseline, 0) } }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            ComboBox { id: versions; objectName: "sequenceVersionChoice"; Layout.fillWidth: true; textRole: "name"; Accessible.name: qsTr("剪辑版本")
                displayText: count === 0 ? qsTr("暂无剪辑版本") : currentText
                enabled: !dialog.sources.busy; onActivated: dialog.refresh(model[currentIndex].versionId) }
            Button { objectName: "newSequence"; icon.source: "icons/plus.svg"; highlighted: !dialog.sequence.versionId; text: qsTr("新建"); enabled: !dialog.projects.audioIoBusy; onClicked: { newVersion.baseline = dialog.projects.editSequenceSnapshot(); newVersion.open() } }
            Button { objectName: "openSequencePreview"; visible: Boolean(dialog.sequence.versionId); icon.source: "icons/shots.svg"; text: qsTr("共同预览…"); enabled: dialog.editable; onClicked: previewDialog.showPreview(dialog.baseline) }
            Button { objectName: "openSequenceExport"; visible: Boolean(dialog.sequence.versionId); primaryAction: true; icon.source: "icons/export.svg"; text: qsTr("导出成片…"); Accessible.name: text; enabled: dialog.editable
                onClicked: exportDialog.showExport(dialog.baseline) }
            Button { objectName: "refreshSequence"; flat: true; text: qsTr("重新读取"); enabled: !dialog.projects.audioIoBusy; onClicked: dialog.refresh() }
        }
        Label { Layout.fillWidth: true; visible: dialog.stale; color: Theme.warning; wrapMode: Text.Wrap; text: qsTr("作品内容已变化。请重新读取后编辑；已打开的片段草稿不会覆盖新内容。") }
        TabBar {
            id: toolTabs
            objectName: "sequenceToolTabs"
            Layout.fillWidth: true
            visible: Boolean(dialog.sequence.versionId)
            TabButton { text: qsTr("剪辑与编排") }
            TabButton { text: qsTr("画面与特效") }
            TabButton { text: qsTr("素材与版本") }
            TabButton { text: qsTr("标记与管理") }
        }
        Flow {
            Layout.fillWidth: true; spacing: 6
            visible: toolTabs.visible && toolTabs.currentIndex === 0
            Button { objectName: "undoSequence"; text: qsTr("撤销剪辑"); enabled: dialog.editable && Boolean(dialog.editHistory.canUndo)
                onClicked: dialog.applyEditResult(dialog.projects.undoEditSequence(dialog.baseline)) }
            Button { objectName: "redoSequence"; text: qsTr("重做剪辑"); enabled: dialog.editable && Boolean(dialog.editHistory.canRedo)
                onClicked: dialog.applyEditResult(dialog.projects.redoEditSequence(dialog.baseline)) }
            Button { objectName: "openSequenceCut"; text: qsTr("拆分与拼接…"); Accessible.name: text; enabled: dialog.editable
                onClicked: cutDialog.showCut(dialog.baseline) }
            Button { objectName: "openSequenceFineEdit"; text: qsTr("精细裁剪…"); Accessible.name: text; enabled: dialog.editable
                onClicked: fineEditDialog.showEditor(dialog.baseline) }
            Button { objectName: "openSequenceAssembly"; text: qsTr("复制、插入与替换…"); Accessible.name: text; enabled: dialog.editable
                onClicked: assemblyDialog.showAssembly(dialog.baseline) }
            Button { objectName: "openSequenceMove"; text: qsTr("跨轨移动…"); Accessible.name: text; enabled: dialog.editable
                onClicked: moveDialog.showMove(dialog.baseline) }
            Button { objectName: "openSequenceSync"; text: qsTr("同步关系…"); Accessible.name: text; enabled: dialog.editable
                onClicked: syncDialog.showSynchronization(dialog.baseline) }
        }
        Flow {
            Layout.fillWidth: true; spacing: 6
            visible: toolTabs.visible && toolTabs.currentIndex === 1
            Button { objectName: "openSequenceVideoEffects"; text: qsTr("画面效果与关键帧…"); Accessible.name: text; enabled: dialog.editable; onClicked: effectsDialog.showEditor(dialog.baseline) }
            Button { objectName: "openSequenceVideoRetime"; text: qsTr("画面变速、倒放与定格…"); Accessible.name: text; enabled: dialog.editable; onClicked: retimeDialog.showEditor(dialog.baseline) }
            Button { objectName: "openSequenceVideoTransitions"; text: qsTr("画面转场与淡入淡出…"); Accessible.name: text; enabled: dialog.editable; onClicked: transitionsDialog.showEditor(dialog.baseline) }
            Button { objectName: "openSequenceMulticam"; text: qsTr("多机位选段…"); Accessible.name: text; enabled: dialog.editable; onClicked: multicamDialog.showMulticam(dialog.baseline) }
        }
        Flow {
            Layout.fillWidth: true; spacing: 6
            visible: toolTabs.visible && toolTabs.currentIndex === 2
            Button { objectName: "openSequenceHistory"; text: qsTr("历史与版本比较…"); enabled: dialog.editable
                onClicked: historyDialog.showHistory(dialog.baseline) }
            Button { objectName: "openSequenceFormat"; text: qsTr("版本规格…"); enabled: dialog.editable
                onClicked: formatDialog.showFormat(dialog.baseline) }
            Button { objectName: "openMediaSupport"; text: qsTr("媒体属性与支持范围…"); Accessible.name: text; enabled: dialog.editable
                onClicked: supportDialog.showSupport(dialog.baseline, "") }
            Button { objectName: "openVideoProxies"; text: qsTr("视频代理…"); Accessible.name: text; enabled: dialog.editable
                onClicked: proxyDialog.showProxies(dialog.baseline) }
        }
        Flow {
            Layout.fillWidth: true; spacing: 6
            visible: toolTabs.visible && toolTabs.currentIndex === 3
            Button { objectName: "openSequenceAnnotations"; text: qsTr("标记与待办…"); enabled: dialog.editable
                onClicked: annotationsDialog.showAnnotations(dialog.baseline) }
            Button { objectName: "openSequenceGroups"; text: qsTr("分组与复用…"); enabled: dialog.editable
                onClicked: groupsDialog.showGroups(dialog.baseline) }
            Button { objectName: "openSequenceLocks"; text: qsTr("锁定保护…"); enabled: dialog.editable
                onClicked: locksDialog.showLocks(dialog.baseline) }
            Button { objectName: "openSequenceProduction"; text: qsTr("制作状态…"); Accessible.name: text; enabled: dialog.editable
                onClicked: productionDialog.showProduction(dialog.baseline) }
        }
        Label { Layout.fillWidth: true; visible: dialog.localError.length > 0; text: dialog.localError; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.error }
        Label { Layout.fillWidth: true; visible: dialog.sources.message.length > 0; text: dialog.sources.message; wrapMode: Text.Wrap; textFormat: Text.PlainText }
        Button { visible: dialog.sources.busy; objectName: "cancelSequenceSource"; text: qsTr("取消素材添加"); onClicked: dialog.sources.cancel() }
        ScrollView {
            id: scroll; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; spacing: 12
                Label {
                    visible: !dialog.sequence.versionId
                    Layout.fillWidth: true
                    padding: 24
                    horizontalAlignment: Text.AlignHCenter
                    color: Theme.secondary
                    wrapMode: Text.Wrap
                    text: qsTr("点击“新建”创建剪辑版本，再添加画面和声音。\n分镜的计划时长不会自动当作实际片段时长。")
                    background: Rectangle { color: Theme.field; radius: 8 }
                }
                RowLayout {
                    visible: Boolean(dialog.sequence.versionId); Layout.fillWidth: true
                    TextField { id: versionName; objectName: "sequenceVersionName"; Layout.fillWidth: true; Accessible.name: qsTr("剪辑版本名称"); enabled: dialog.editable }
                    Button { text: qsTr("改名"); enabled: dialog.editable; onClicked: dialog.applyEditResult(dialog.projects.renameEditSequence(dialog.baseline, versionName.text)) }
                    Button { objectName: "copySequence"; text: qsTr("复制为新版本"); enabled: dialog.editable; onClicked: {
                        var id = dialog.projects.copyEditSequence(dialog.baseline, versionName.text + qsTr(" · 副本"))
                        if (id.length) dialog.refresh(id); else dialog.localError = dialog.projects.errorMessage
                    } }
                }
                Label { Layout.fillWidth: true; visible: Boolean(dialog.sequence.versionId); textFormat: Text.PlainText; wrapMode: Text.Wrap
                    color: Theme.secondary
                    text: qsTr("%1 · %2×%3 · %4/%5 帧/秒 · 当前时长 %6 秒 · %7 声道\n画面轨越靠后，覆盖顺序越高；声音轨会共同混合。")
                        .arg(dialog.sequence.language || "").arg(dialog.sequence.width || 0).arg(dialog.sequence.height || 0)
                        .arg(dialog.sequence.frameRate ? dialog.sequence.frameRate.numerator : 0).arg(dialog.sequence.frameRate ? dialog.sequence.frameRate.denominator : 1)
                        .arg(dialog.durationSeconds().toFixed(3)).arg(dialog.sequence.channels || 2)
                }
                Flow {
                    visible: Boolean(dialog.sequence.versionId); Layout.fillWidth: true; spacing: 8
                    Button { objectName: "addSequenceVideoTrack"; text: qsTr("添加画面轨"); enabled: dialog.editable; onClicked: dialog.applyEditResult(dialog.projects.addEditSequenceTrack(dialog.baseline, "video", qsTr("画面 %1").arg(dialog.sequence.videoTracks.length + 1))) }
                    Button { objectName: "addSequenceAudioTrack"; text: qsTr("添加声音轨"); enabled: dialog.editable; onClicked: dialog.applyEditResult(dialog.projects.addEditSequenceTrack(dialog.baseline, "audio", qsTr("声音 %1").arg(dialog.sequence.audioTracks.length + 1))) }
                    Button { objectName: "openSequenceSubtitles"; text: qsTr("字幕关联…"); enabled: dialog.editable; onClicked: subtitleDialog.showBindings(dialog.baseline) }
                    Button { objectName: "openSequenceGraphics"; text: qsTr("图片、标题与图形…"); enabled: dialog.editable; onClicked: graphicsDialog.showGraphics(dialog.baseline) }
                    Button { objectName: "openAudioAutomation"; text: qsTr("声音自动化…"); Accessible.name: text; enabled: dialog.editable; onClicked: audioAutomationDialog.showEditor(dialog.baseline, "") }
                }
                Label { objectName: "sequenceReviewTargetLocation"; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    visible: dialog.reviewTargetFrame >= 0
                    text: {
                        var track = dialog.tracks.find(function(item) { return item.id === dialog.reviewTargetTrackId }) || ({})
                        var clip = (track.clips || []).find(function(item) { return item.id === dialog.reviewTargetClipId }) || ({})
                        return qsTr("已定位：%1 · 轨道 %2 · 片段 %3").arg(qsTr("序列帧 %1").arg(dialog.reviewTargetFrame))
                            .arg(track.name || qsTr("未知轨道")).arg(clip.source ? dialog.label(clip.source.assetId) : qsTr("未知片段"))
                    } }
                Repeater {
                    model: dialog.projects.editSequences.filter(function(s) { return s.versionId === dialog.selectedVersion })
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Label { Layout.fillWidth: true; visible: parent.modelData.sourceError.length > 0; color: Theme.error; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: parent.modelData.sourceError }
                        Repeater { model: parent.modelData.issues
                            delegate: Label { required property var modelData; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.warning; text: modelData.message } }
                    }
                }
                Repeater {
                    model: dialog.tracks
                    delegate: Frame {
                        id: trackCard; required property var modelData
                        Layout.fillWidth: true
                        readonly property color trackColor: modelData.type === "video" ? "#86B7F8" : Theme.success
                        background: Rectangle {
                            color: Theme.field; border.color: Theme.border; radius: 7
                            Rectangle {
                                x: 1; y: 10; width: 3; height: parent.height - 20
                                radius: 1; color: trackCard.trackColor
                            }
                        }
                        ColumnLayout {
                            anchors.fill: parent; spacing: 8
                            Flow {
                                Layout.fillWidth: true; spacing: 6
                                Label {
                                    height: Theme.controlHeight; verticalAlignment: Text.AlignVCenter
                                    text: trackCard.modelData.type === "video" ? qsTr("画面") : qsTr("声音")
                                    color: trackCard.trackColor
                                    rightPadding: 6
                                }
                                TextField { id: trackName; width: Math.min(220, parent.width); text: trackCard.modelData.name; Accessible.name: qsTr("轨道名称"); enabled: dialog.editable }
                                CheckBox { id: enabledTrack; text: trackCard.modelData.type === "video" ? qsTr("显示") : qsTr("发声"); checked: trackCard.modelData.enabled; enabled: dialog.editable }
                                Button { text: qsTr("保存轨道"); enabled: dialog.editable; onClicked: dialog.applyEditResult(dialog.projects.changeEditSequenceTrack(dialog.baseline, trackCard.modelData.id, trackName.text, enabledTrack.checked, 0)) }
                                Button { text: qsTr("前移"); enabled: dialog.editable; onClicked: dialog.applyEditResult(dialog.projects.changeEditSequenceTrack(dialog.baseline, trackCard.modelData.id, trackName.text, enabledTrack.checked, -1)) }
                                Button { text: qsTr("后移"); enabled: dialog.editable; onClicked: dialog.applyEditResult(dialog.projects.changeEditSequenceTrack(dialog.baseline, trackCard.modelData.id, trackName.text, enabledTrack.checked, 1)) }
                                Button { objectName: "addSequenceSource_" + trackCard.modelData.id; text: qsTr("添加片段…"); enabled: dialog.editable; onClicked: sourceDialog.showTrack(trackCard.modelData) }
                                Button { text: qsTr("移除轨道"); enabled: dialog.editable; onClicked: removeDialog.ask("track", trackCard.modelData.id, trackCard.modelData.name) }
                            }
                            Rectangle {
                                id: trackTimeline; Layout.fillWidth: true; Layout.preferredHeight: 34; color: "#0C1016"; clip: true; radius: 4
                                Repeater {
                                    model: trackCard.modelData.clips
                                    delegate: Rectangle {
                                        required property var modelData
                                        objectName: modelData.id === dialog.reviewTargetClipId ? "sequenceReviewTargetClip_" + modelData.id : ""
                                        x: dialog.clipStart(modelData, trackCard.modelData.type) / Math.max(.001, dialog.durationSeconds()) * parent.width
                                        width: Math.max(2, dialog.clipLength(modelData, trackCard.modelData.type) / Math.max(.001, dialog.durationSeconds()) * parent.width)
                                        height: 26; y: 4; radius: 2; color: trackCard.modelData.type === "video" ? "#417AB6" : "#39856F"
                                        opacity: trackCard.modelData.enabled && !modelData.muted ? 1 : .35
                                        border.width: modelData.id === dialog.reviewTargetClipId ? 2 : 0
                                        border.color: "#FFCE85"
                                    }
                                }
                                Rectangle { objectName: dialog.reviewTargetTrackId === trackCard.modelData.id ? "sequenceReviewTargetPlayhead_" + trackCard.modelData.id : ""
                                    visible: dialog.reviewTargetTrackId === trackCard.modelData.id && dialog.reviewTargetFrame >= 0
                                    x: dialog.reviewTargetFrame * dialog.sequence.frameRate.denominator / dialog.sequence.frameRate.numerator
                                        / Math.max(.001, dialog.durationSeconds()) * parent.width
                                    y: 0; width: 2; height: parent.height; color: "#FFCE85" }
                            }
                            Label { color: Theme.secondary; visible: trackCard.modelData.clips.length === 0; text: qsTr("空轨道 · 添加真实媒体片段后可调整位置和裁剪范围") }
                            Repeater {
                                model: trackCard.modelData.clips
                                delegate: RowLayout {
                                    id: clipRow; required property var modelData
                                    Layout.fillWidth: true
                                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                        text: dialog.label(clipRow.modelData.source.assetId) + "\n" + qsTr("位置 %1 秒 · 时长 %2 秒 · 源区间 [%3, %4)")
                                            .arg(dialog.clipStart(clipRow.modelData, trackCard.modelData.type).toFixed(3)).arg(dialog.clipLength(clipRow.modelData, trackCard.modelData.type).toFixed(3))
                                            .arg(clipRow.modelData.sourceIn).arg(clipRow.modelData.sourceOut)
                                            + (trackCard.modelData.type === "audio" ? " · " + qsTr("%1 dB%2").arg(clipRow.modelData.gainDb).arg(clipRow.modelData.muted ? qsTr(" · 静音") : "") : "")
                                    }
                                    Button { objectName: "inspectSequenceOrigins_" + clipRow.modelData.id; text: qsTr("来源…"); enabled: dialog.editable; onClicked: originsDialog.showOrigins(dialog.baseline, clipRow.modelData.id) }
                                    Button { objectName: "editSequenceClip_" + clipRow.modelData.id; text: qsTr("调整"); enabled: dialog.editable; onClicked: clipEditor.showClip(dialog.baseline, clipRow.modelData, trackCard.modelData.type) }
                                    Button { text: qsTr("移除"); enabled: dialog.editable; onClicked: removeDialog.ask("clip", clipRow.modelData.id, dialog.label(clipRow.modelData.source.assetId)) }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    footer: DialogButtonBox { Button { text: qsTr("关闭"); onClicked: dialog.close() } }
    Dialog {
        id: newVersion; objectName: "newSequenceDialog"; property var baseline: ({})
        title: qsTr("新建剪辑版本"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(500, parent.width - 32); height: Math.min(620, parent.height - 32)
        onOpened: { newName.text = qsTr("剪辑 1"); newLanguage.text = "中文"; createError.text = "" }
        contentItem: ScrollView {
            id: creationScroll; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: creationScroll.availableWidth
                Label { text: qsTr("名称") }
                TextField { id: newName; objectName: "newSequenceName"; Layout.fillWidth: true; Accessible.name: qsTr("新剪辑名称") }
                Label { text: qsTr("语言") }
                TextField { id: newLanguage; objectName: "newSequenceLanguage"; Layout.fillWidth: true; Accessible.name: qsTr("剪辑语言") }
                Label { text: qsTr("帧率（不同来源按实际时间重复或抽取帧）") }
                ComboBox { id: rate; objectName: "newSequenceRate"; Layout.fillWidth: true; Accessible.name: qsTr("剪辑帧率"); textRole: "name"; currentIndex: 1
                    model: [{name:"24",n:24,d:1},{name:"25",n:25,d:1},{name:"30",n:30,d:1},{name:"23.976 (24000/1001)",n:24000,d:1001},{name:"29.97 (30000/1001)",n:30000,d:1001},{name:"59.94 (60000/1001)",n:60000,d:1001}] }
                Label { text: qsTr("画幅") }
                ComboBox { id: extent; objectName: "newSequenceExtent"; Layout.fillWidth: true; Accessible.name: qsTr("剪辑画幅"); textRole: "name"
                    model: [{name:qsTr("横屏 1920×1080"),w:1920,h:1080},{name:qsTr("竖屏 1080×1920"),w:1080,h:1920},{name:qsTr("方形 1080×1080"),w:1080,h:1080}] }
                Label { id: createError; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.error }
            }
        }
        footer: DialogButtonBox {
            Button { primaryAction: true; objectName: "confirmNewSequence"; text: qsTr("创建"); onClicked: {
                var r = rate.model[rate.currentIndex], e = extent.model[extent.currentIndex]
                var id = dialog.projects.createEditSequence(newVersion.baseline, newName.text, newLanguage.text, r.n, r.d, e.w, e.h)
                if (id.length) { dialog.refresh(id); newVersion.close() } else createError.text = dialog.projects.errorMessage
            } }
            Button { text: qsTr("取消"); onClicked: newVersion.close() }
        }
    }
    Dialog {
        id: sourceDialog; objectName: "sequenceSourceDialog"; property var track: ({}); property var baseline: ({})
        title: qsTr("添加实际媒体片段"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(640, parent.width - 32); height: Math.min(520, parent.height - 32)
        function showTrack(value) { dialog.sources.clearReview(); track = value; baseline = dialog.baseline; sourceChoice.model = dialog.sources.choices(baseline, value.type); sourceChoice.currentIndex = sourceChoice.count ? 0 : -1; sourceStart.text = "0"; stream.value = 0; sourceError.text = ""; open() }
        contentItem: ScrollView {
          id: sourceScroll; contentWidth: availableWidth; clip: true
          ColumnLayout {
            width: sourceScroll.availableWidth
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("选择作品素材或本语言已采用的录音。片段将按真实解码范围添加；原件保持不变。") }
            ComboBox { id: sourceChoice; objectName: "sequenceSourceChoice"; Layout.fillWidth: true; textRole: "label"; Accessible.name: qsTr("剪辑媒体来源") }
            Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: sourceDialog.track.type === "video" ? qsTr("序列起点（视频帧，首帧为 0）") : qsTr("序列起点（48,000 Hz 采样，48,000 = 1 秒）") }
            TextField { id: sourceStart; objectName: "sequenceSourceStart"; Layout.fillWidth: true; Accessible.name: qsTr("新片段序列起点") }
            Label { text: qsTr("媒体流序号（多流文件需选择对应声音或画面）") }
            SpinBox { id: stream; objectName: "sequenceSourceStream"; from: 0; to: 255; editable: true; Accessible.name: qsTr("来源媒体流序号") }
            Button { objectName: "inspectSequenceSource"; text: qsTr("查看此素材的流和支持范围…"); Accessible.name: text
                enabled: sourceChoice.currentIndex >= 0 && !dialog.projects.audioIoBusy
                onClicked: supportDialog.showSupport(sourceDialog.baseline, sourceChoice.model[sourceChoice.currentIndex].assetId) }
            Label { visible: sourceDialog.track.type === "audio"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: qsTr("新声音片段使用 0 dB；添加后可独立调整音量和静音，不改动候选的试听设置。") }
            Label { id: sourceError; Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.error }
          }
        }
        footer: DialogButtonBox {
            Button { primaryAction: true; objectName: "confirmSequenceSource"; text: qsTr("核验并添加"); enabled: dialog.editable && sourceChoice.currentIndex >= 0; onClicked: {
                if (!sourceStart.text.trim().length) { sourceError.text = qsTr("请填写片段序列起点，首帧或首采样为 0。"); return }
                if (dialog.sources.add(sourceDialog.baseline, sourceDialog.track.id, sourceChoice.model[sourceChoice.currentIndex].key, stream.value, Number(sourceStart.text))) sourceDialog.close()
                else sourceError.text = dialog.sources.message
            } }
            Button { text: qsTr("取消"); onClicked: sourceDialog.close() }
        }
    }
    Dialog {
        id: removeDialog; property string kind: ""; property string targetId: ""; property var baseline: ({})
        title: qsTr("确认移除剪辑关系"); modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(480, parent.width - 32)
        function ask(type, id, name) { kind = type; targetId = id; baseline = dialog.baseline; removeText.text = qsTr("移除“%1”？轨道移除时会一并移除其中片段；素材原件、录音候选和其他版本保持。 ").arg(name); open() }
        contentItem: Label { id: removeText; wrapMode: Text.Wrap; textFormat: Text.PlainText }
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: dialog.applyEditResult(kind === "track" ? dialog.projects.removeEditSequenceTrack(baseline, targetId, true) : dialog.projects.removeEditSequenceClip(baseline, targetId, true))
    }
}
