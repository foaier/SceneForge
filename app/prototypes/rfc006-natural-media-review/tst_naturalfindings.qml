import QtQuick
import QtTest
import "../../qml" as SceneForgeApp

// Opt-in detector-density check on a locally retained, licensed movie sample.
// The clip does not carry actor image/privacy rights for publication.
TestCase {
    name: "NaturalFindingDensityReview"
    when: windowShown
    property var appWindow: null
    property string version: ""
    property string mediaRoot: Qt.resolvedUrl("../../build/external-media/").toString().replace(/^file:\/\/\//, "")
    Component { id: main; SceneForgeApp.Main { visible: true; width: 1100; height: 760 } }

    function cleanup() {
        sequencePreviewController.cancel()
        tryCompare(sequencePreviewController, "busy", false, 30000)
        sequencePreviewController.reset()
        sequenceSourceController.cancel()
        tryCompare(sequenceSourceController, "busy", false, 30000)
        sequenceSourceController.clearReview()
        if (appWindow) appWindow.destroy()
        appWindow = null
        projectController.retrySave()
        tryCompare(projectController, "saveStatus", "saved", 10000)
        if (projectController.hasOpenProject) verify(projectController.closeProject())
    }

    function test_naturalMovieDistributedFindingDensity() {
        verify(sequenceProbeAvailable && sequencePlaybackAvailable)
        verify(projectController.setLibraryRoot(documentExportDirectory + "/natural-findings-" + Date.now()))
        verify(projectController.createProject("Mango 自然素材画面检查密度", "", "series"))
        verify(projectController.createScene())
        verify(projectController.createShot(projectController.scenes[0].id))
        version = projectController.createEditSequence(projectController.editSequenceSnapshot(), "自然素材检查", "中文", 24, 1, 640, 268)
        verify(version.length > 0)
        appWindow = main.createObject(null)
        verify(appWindow !== null)
        waitForRendering(appWindow.contentItem)
        appWindow.requestActivate()
        tryCompare(appWindow, "active", true)

        var source = "file:///" + mediaRoot + "tears_of_steel_review_cfr709.mp4"
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "video", source, "video_reference"),
            projectController.errorMessage)
        var choice = sequenceSourceController.choices(projectController.editSequenceSnapshot(version), "video")
            .filter(function(item) { return item.label.endsWith("tears_of_steel_review_cfr709.mp4") })
        compare(choice.length, 1)
        var snapshot = projectController.editSequenceSnapshot(version)
        var trackId = snapshot.sequence.videoTracks[0].id
        verify(sequenceSourceController.add(snapshot, trackId, choice[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 120000)
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        snapshot = projectController.editSequenceSnapshot(version)
        var clip = snapshot.sequence.videoTracks[0].clips[0]
        verify(projectController.changeEditSequenceClip(snapshot, clip.id,
            {sourceIn: 0, sourceOut: 17620, start: 0}), projectController.errorMessage)
        snapshot = projectController.editSequenceSnapshot(version)
        var audioPath = "tears_of_steel_48k_pcm24.wav"
        verify(projectController.importShotMediaAsset(projectController.shots[0].id, "audio",
            "file:///" + mediaRoot + audioPath, "audio_other"), projectController.errorMessage)
        var audioChoices = sequenceSourceController.choices(projectController.editSequenceSnapshot(version), "audio")
            .filter(function(item) { return item.label.endsWith(audioPath) })
        compare(audioChoices.length, 1)
        snapshot = projectController.editSequenceSnapshot(version)
        var audioTrackId = snapshot.sequence.audioTracks[0].id
        verify(sequenceSourceController.add(snapshot, audioTrackId, audioChoices[0].key, 0, 0))
        tryCompare(sequenceSourceController, "busy", false, 120000)
        if (sequenceSourceController.status === "confirmation_required") {
            console.info("NATURAL_AUDIO_LIMITED_SUPPORT", JSON.stringify(sequenceSourceController.supportReport))
            verify(sequenceSourceController.confirmLimited(sequenceSourceController.reviewToken, true))
            tryCompare(sequenceSourceController, "busy", false, 120000)
        }
        compare(sequenceSourceController.status, "completed", sequenceSourceController.message)
        snapshot = projectController.editSequenceSnapshot(version)
        var audioClip = snapshot.sequence.audioTracks[0].clips[0]
        compare(audioClip.startSample, 0)
        compare(audioClip.sourceIn, 0)
        compare(audioClip.sourceSampleRate, 48000)
        compare(audioClip.sourceSampleCount, 35236467)
        compare(audioClip.sourceOut, audioClip.sourceSampleCount)

        // Twelve two-second excerpts span the full 12-minute movie. Keep each
        // preview short enough to remain inside the product's preparation budget.
        // The WAV ends 3,533 samples before the video, so the final 73.6 ms are
        // outside source coverage and cannot provide an AV-sync verdict.
        var starts = [0, 1600, 3200, 4800, 6400, 8000, 9600, 11200, 12800, 14400, 16000, 17572]
        compare(starts[0], 0)
        compare(starts[starts.length - 1] + 48, 17620)
        for (var i = 1; i < starts.length; ++i)
            verify(starts[i] > starts[i - 1] + 48, "Distributed excerpts overlap or are out of order")
        var counts = {}, audioCounts = {}, covered = {}, samples = [], findingRanges = [], audioFindingRanges = [], audioSamples = []
        var analyzedFrames = 0, truncated = false
        for (var first of starts) {
            var end = first + 48
            var plan = sequencePreviewController.plan(snapshot, first, end, 320)
            verify(plan.ready, plan.error)
            verify(sequencePreviewController.start(snapshot, first, end, 320, false, false))
            tryCompare(sequencePreviewController, "busy", false, 180000)
            compare(sequencePreviewController.status, "completed", sequencePreviewController.message)
            var report = sequencePreviewController.report.videoFrameAnalysis
            compare(report.state, "complete")
            compare(report.analyzedFrames, 48)
            analyzedFrames += report.analyzedFrames
            truncated = truncated || report.truncated || report.contextFindingsTruncated
            var audio = sequencePreviewController.report.audioSignalAnalysis
            compare(audio.sampleRate, 48000)
            compare(audio.channelCount, 2)
            compare(audio.sequenceFirstSample, first * 2000)
            compare(audio.sequenceEndSample, end * 2000)
            compare(audio.channels.length, 2)
            var audioSample = {firstFrame:first, endFrame:end, firstSample:audio.sequenceFirstSample,
                endSample:audio.sequenceEndSample, findingsByRule:{}, channels:[]}
            for (var channel of audio.channels) {
                verify(isFinite(channel.peak) && isFinite(channel.rms), JSON.stringify(channel))
                audioSample.channels.push({label:channel.label, peak:channel.peak, rms:channel.rms,
                    peakDbfs:channel.peakDbfs, rmsDbfs:channel.rmsDbfs, truePeakDbtp:channel.truePeakDbtp})
            }
            for (var audioFinding of audio.findings) {
                audioCounts[audioFinding.rule] = (audioCounts[audioFinding.rule] || 0) + 1
                audioSample.findingsByRule[audioFinding.rule] = (audioSample.findingsByRule[audioFinding.rule] || 0) + 1
                verify(audioFinding.firstFrame >= first && audioFinding.endFrame <= end
                    && audioFinding.endFrame > audioFinding.firstFrame,
                    "Audio finding range escaped its analyzed excerpt: " + JSON.stringify(audioFinding))
                verify(audioFinding.editTargets.some(function(target) {
                    return target.mediaType === "audio" && target.clipId === audioClip.id
                }), "Audio finding cannot return to its source clip: " + JSON.stringify(audioFinding))
                audioFindingRanges.push({rule:audioFinding.rule, firstFrame:audioFinding.firstFrame,
                    endFrame:audioFinding.endFrame, sequenceFrame:audioFinding.sequenceFrame})
            }
            audioSamples.push(audioSample)
            var sampleRules = {}, sampleRanges = []
            for (var finding of report.findings) {
                counts[finding.rule] = (counts[finding.rule] || 0) + 1
                sampleRules[finding.rule] = (sampleRules[finding.rule] || 0) + 1
                verify(finding.firstFrame >= first && finding.endFrame <= end && finding.endFrame > finding.firstFrame,
                    "Finding range escaped its analyzed excerpt: " + JSON.stringify(finding))
                var range = {rule:finding.rule, firstFrame:finding.firstFrame, endFrame:finding.endFrame,
                    sequenceFrame:finding.sequenceFrame}
                sampleRanges.push(range)
                findingRanges.push(range)
                for (var frame = finding.firstFrame; frame < finding.endFrame; ++frame)
                    covered[finding.rule + ":" + frame] = true
            }
            samples.push({firstFrame:first, endFrame:end, findingCount:report.findings.length, rules:sampleRules,
                findingRanges:sampleRanges})
        }
        var coveredByRule = {}
        for (var key in covered) {
            var rule = key.substring(0, key.lastIndexOf(":"))
            coveredByRule[rule] = (coveredByRule[rule] || 0) + 1
        }
        console.info("NATURAL_DETECTION_DENSITY", JSON.stringify({
            sample: "Tears of Steel review copy and timeline-mapped 48 kHz PCM audio, twelve distributed 2-second excerpts",
            frames: analyzedFrames,
            movieFrames: 17620,
            sampledPercent: 100 * analyzedFrames / 17620,
            findingsByRule: counts,
            counts: counts,
            coveredFrames: coveredByRule,
            findingRanges: findingRanges,
            audioSourceSamples: audioClip.sourceSampleCount,
            videoPresentationSamples: 17620 * 2000,
            audioEndsBeforeVideoBySamples: 17620 * 2000 - audioClip.sourceSampleCount,
            audioFindingsByRule: audioCounts,
            audioFindingRanges: audioFindingRanges,
            audioExcerpts: audioSamples,
            truncated: truncated,
            excerpts: samples
        }))
        compare(analyzedFrames, starts.length * 48)
        verify(!truncated)
    }
}
