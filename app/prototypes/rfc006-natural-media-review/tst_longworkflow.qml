import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

// Opt-in performance evidence: five views of one authorized movie, not five
// separately captured cameras. Keep the full licensed input under build/.
TestCase {
    id: review
    name: "NaturalLongWorkflow"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property double previewStarted: 0
    property string mediaRoot: Qt.resolvedUrl("../../build/external-media/").toString().replace(/^file:\/\/\//, "")
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1100; height: 760 } }
    Connections {
        target: sequencePreviewController
        function onChanged() {
            console.info("PREVIEW_PHASE", sequencePreviewController.status, Date.now() - review.previewStarted)
        }
    }
    Connections {
        target: sequenceSourceController
        function onChanged() { console.info("SOURCE_PHASE", sequenceSourceController.status, sequenceSourceController.message) }
    }
    function snapshot() { return projectController.editSequenceSnapshot(version) }
    function addSource(type, key, track) {
        var started = Date.now()
        verify(sequenceSourceController.add(snapshot(), track, key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 300000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        console.info("ADD_MS", type, Date.now() - started)
    }
    function importSource(type, name) {
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, type,
            "file:///" + mediaRoot + name, type === "video" ? "video_reference" : "audio_other"), projectController.errorMessage)
        var choices = sequenceSourceController.choices(snapshot(), type).filter(function(c) { return c.label.endsWith(name) })
        compare(choices.length, 1)
        return choices[0].key
    }
    function play(groupId, first, end, proxy) {
        var before = JSON.stringify(snapshot())
        var plan = sequencePreviewController.plan(snapshot(), first, end, 640, groupId)
        verify(plan.ready, plan.error)
        previewStarted = Date.now()
        verify(sequencePreviewController.start(snapshot(), first, end, 640, false, proxy, groupId))
        tryCompare(sequencePreviewController, "busy", false, 600000)
        compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
        var r = sequencePreviewController.report
        compare(r.playedSamples, (end - first) * 2000)
        compare(r.completedPasses, 1)
        compare(r.videoSourceMode, proxy ? "proxy" : "original")
        console.info("WINDOW_RESULT", JSON.stringify({first:first,end:end,totalMs:Date.now()-previewStarted,
            mode:r.videoSourceMode,published:r.publishedVideoFrames,skipped:r.skippedVideoFrames,proxies:r.videoProxies}))
        compare(JSON.stringify(snapshot()), before)
        sequencePreviewController.reset()
    }
    function cleanup() {
        sequencePreviewController.cancel(); tryCompare(sequencePreviewController, "busy", false, 30000); sequencePreviewController.reset()
        sequenceSourceController.cancel(); tryCompare(sequenceSourceController, "busy", false, 30000); sequenceSourceController.clearReview()
        videoProxyController.cancel(); tryCompare(videoProxyController, "busy", false, 30000); videoProxyController.reset()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave(); tryCompare(projectController, "saveStatus", "saved", 10000)
        if (projectController.hasOpenProject) verify(projectController.closeProject())
    }
    function test_tenMinuteFiveViewsCancelAndProxy() {
        verify(sequenceProbeAvailable && sequencePlaybackAvailable)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/natural-long-" + Date.now()))
        verify(projectController.createProject("Mango 十分钟同源五视图性能", "", "series"))
        verify(projectController.createScene()); verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "十分钟组合", "中文", 24, 1, 640, 268)
        verify(version.length > 0)
        appWindow = main.createObject(null); verify(appWindow !== null)
        waitForRendering(appWindow.contentItem); appWindow.requestActivate(); tryCompare(appWindow, "active", true)
        // Exercise the normal manager lifetime. Main's startup popup transitions
        // must finish before a controller job is started by this opt-in harness.
        var manager = findChild(appWindow, "sequenceManagerDialog")
        manager.showManager(version); tryCompare(manager, "opened", true)
        waitForRendering(appWindow.contentItem)
        var key = importSource("video", "tears_of_steel_review_cfr709.mp4"), cameras = []
        for (var i = 0; i < 5; ++i) {
            if (i > 0) verify(projectController.addEditSequenceTrack(snapshot(), "video", "同源视图 " + (i+1)))
            addSource("video", key, snapshot().sequence.videoTracks[i].id)
            var clip = snapshot().sequence.videoTracks[i].clips[0]
            verify(projectController.changeEditSequenceClip(snapshot(), clip.id, {sourceIn:0,sourceOut:14400,start:0}), projectController.errorMessage)
            cameras.push(clip.id)
        }
        key = importSource("audio", "tears_of_steel_48k_pcm24.wav")
        addSource("audio", key, snapshot().sequence.audioTracks[0].id)
        var audio = snapshot().sequence.audioTracks[0].clips[0]
        verify(projectController.changeEditSequenceClip(snapshot(), audio.id, {sourceIn:0,sourceOut:28800000,start:0}), projectController.errorMessage)
        var baseline = snapshot(), values = {operation:"create",groupId:"",name:"同源基准",referenceId:audio.id,memberIds:cameras.concat([audio.id])}
        var impact = projectController.previewEditSequenceSynchronization(baseline, values)
        verify(impact.ready, impact.error)
        verify(projectController.applyEditSequenceSynchronization(baseline, values, impact.confirmation), projectController.errorMessage)
        values = {operation:"create",groupId:"",name:"同源五视图",syncGroupId:snapshot().sequence.syncGroups[0].id,
            audioId:audio.id,cameraIds:cameras,cameraId:"",firstFrame:"0",endFrame:"0"}
        baseline = snapshot(); impact = projectController.previewEditSequenceMulticam(baseline, values)
        verify(impact.ready, impact.error)
        verify(projectController.applyEditSequenceMulticam(baseline, values, impact.confirmation), projectController.errorMessage)
        var group = snapshot().sequence.multicamGroups[0].id
        verify(projectController.addEditSequenceTrack(snapshot(), "graphic", "组合标题"))
        verify(projectController.saveEditSequenceGraphic(snapshot(), snapshot().sequence.graphicTracks[0].id, "",
            {alignment:"center",bold:false,color:"#FFFFFFFF",end:"14400",fontFamily:Qt.application.font.family,fontSize:.08,height:.15,
                kind:"text",mode:"frames",name:"性能标题",start:"0",text:"同源五视图压力样例",width:.8,x:.1,y:.8}), projectController.errorMessage)
        // The current 2 GiB preparation budget must reject a continuous ten-minute
        // request promptly; only the explicitly selected windows below are played.
        var started = Date.now(), full = sequencePreviewController.plan(snapshot(), 0, 14400, 640, group)
        verify(!full.ready); console.info("FULL_RANGE_REJECT_MS", Date.now()-started, full.error)
        previewStarted = Date.now()
        verify(sequencePreviewController.start(snapshot(), 0, 48, 640, false, false, group))
        wait(250); started = Date.now(); sequencePreviewController.cancel()
        tryCompare(sequencePreviewController, "busy", false, 10000)
        compare(sequencePreviewController.status, "cancelled")
        console.info("CANCEL_MS", Date.now()-started); sequencePreviewController.reset()
        play(group, 0, 48, false)
        var asset = snapshot().sequence.videoTracks[0].clips[0].source.assetId
        started = Date.now(); verify(videoProxyController.inspect(snapshot(), asset, 0, 640))
        tryCompare(videoProxyController, "busy", false, 300000)
        compare(videoProxyController.status, "review", videoProxyController.message)
        console.info("PROXY_INSPECT_MS", Date.now()-started)
        started = Date.now(); verify(videoProxyController.generate(true))
        tryCompare(videoProxyController, "busy", false, 3600000)
        compare(videoProxyController.status, "review", videoProxyController.message)
        compare(videoProxyController.report.state, "ready")
        console.info("PROXY_GENERATE_MS", Date.now()-started, JSON.stringify(videoProxyController.report))
        videoProxyController.reset()
        play(group, 14352, 14400, true)
        play("", 7200, 7248, false)
        console.info("LONG_PROJECT_SAVED", projectController.currentProjectPath)
    }
}
