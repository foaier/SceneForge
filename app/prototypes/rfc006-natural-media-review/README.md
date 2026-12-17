# RFC-006 natural media review helpers

These standalone tools replay measurements against authorized external media. They call the same chroma key and PCM analysis implementations used by the product; they are not product features or acceptance gates.

## Inputs and rights

The reviewed `Tears of Steel` material is from the Blender Foundation Mango Open Movie project. The project sharing page and source-directory READMEs specify CC BY 3.0 and the credit `(CC) Blender Foundation | mango.blender.org`. The footage and cleaned-plate README also says actors retain personal image and privacy rights. Do not publish or redistribute the sample shots based only on the project media license.

Source locations:

- `https://mango.blender.org/sharing/`
- `https://media.xiph.org/mango/tearsofsteel-footage-exr/README.txt`
- `https://media.xiph.org/mango/tearsofsteel-cleaned-exr/README.txt`
- `https://media.xiph.org/mango/tearsofsteel-footage-exr/SHA1SUMS.txt`
- `https://media.xiph.org/mango/tearsofsteel-cleaned-exr/SHA1SUMS.txt`

The reviewed sequence is `04_1a`: original 16-bit OpenEXR plates from `tearsofsteel-footage-exr/04_1a/linear_hd/` and corresponding alpha plates from `tearsofsteel-cleaned-exr/04_1a/linear_hd/`. It is 1920×1012 at 25 fps. The binaries and generated previews are kept under ignored `app/build/external-media/`, never in the source or test asset tree.

## Rebuild

Configure this directory with the repository's Qt 6.11.2 MinGW installation and build with CMake/Ninja. For example:

```powershell
cmake -S app/prototypes/rfc006-natural-media-review -B app/build/external-media/rfc006-natural-media-review -G Ninja -DCMAKE_PREFIX_PATH=E:/Qt/6.11.2/mingw_64 -DCMAKE_CXX_COMPILER=E:/Qt/Tools/mingw1310_64/bin/g++.exe
cmake --build app/build/external-media/rfc006-natural-media-review --parallel 1
```

Use the fixed FFmpeg under `app/build/media-deps` to convert each EXR to a 16-bit RGBA PNG and place an 8-byte-per-pixel, little-endian RGBA64 decode beside the source PNG with the same base name and suffix `.rgba64`. The review measured the actual decoded PNG samples. The full source EXR SHA-256, official SHA-1, frame number, converted PNG and paired reference must be retained together.

For the checked review the linear EXRs were converted with `zscale=transferin=linear:transfer=iec61966-2-1,format=rgba64le` and tagged sRGB; the decoded PNG bytes were then written as raw `rgba64le` with FFmpeg `-pix_fmt rgba64le -f rawvideo`. Preserve both commands in the local run log if the conversion is repeated.

## Chroma key score

Run:

```powershell
$tool = 'app/build/external-media/rfc006-natural-media-review/ChromaKeyNaturalMediaReview.exe'
$shot = 'app/build/external-media/mango-shot-04_1a'
& $tool "$shot/source_00020_srgb16.png" "$shot/cleaned_0021_srgb16.png" "$shot/keyed.png" "$shot/composite.png" .14 .26 0 1 .8
```

The tool samples the median decoded RGB in source rectangle `(1120,260)-(1340,520)`, unless an explicit key RGB is supplied. It applies the product `keyDisplayFrame` implementation, compares the output alpha with the paired cleaned-plate alpha at a 0.5 threshold, and writes the keyed and blue-background composite. The person ROI is the reference-alpha foreground bounding box expanded by 24 pixels. `soft_edge_alpha_mae` averages alpha error where reference alpha is between 512 and 65023. `matte_edge_green_excess_*` measures the mean `max(0, G-max(R,B))` over that same reference edge. The raw key and settings are reported with global and person-ROI IoU, false positive/negative rates, alpha MAE, edge error and remaining green-screen fraction.

These metrics describe agreement with the supplied cleaned plate for these frames. They do not certify artistic quality, fine hair across different lighting, another camera, or a production-wide error rate.

## Offline matte-score experiments

The checked 2026-12-12 score comparison fits seven single-feature matte scores
on frame 00020, then reuses each threshold and transition width on neighboring
frames 00000 and 00040. The second experiment fits a 21-point blend of the
RGB-distance and green-dominance mattes on frame 00020, freezes the selected
weight and component settings, and evaluates the three stills plus the
contiguous 11-frame motion sample 60–70. Both tools use the same local RGBA64
sidecars and verify their dimensions; reports include SHA-256 input identities.

```powershell
$python = 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'
$shot = 'app/build/external-media/mango-shot-04_1a'
& $python -B app/prototypes/rfc006-natural-media-review/compare-chromakey-models.py `
  $shot "$shot/chromakey-model-comparison-new.json"
& $python -B app/prototypes/rfc006-natural-media-review/compare-chromakey-matte-ensemble.py `
  $shot "$shot/chromakey-model-comparison-new.json" `
  "$shot/chromakey-matte-ensemble-new.json"
```

These experiments found only small, mixed changes on one shot. The motion
sample's paired cleaned-plate alpha is a useful technical reference, not an
artistic acceptance threshold or independent camera sample. Neither experiment
changes the product keyer; see the task log for exact results and limitations.

The cross-frame follow-up fits four score families on still frames 00000 and
00020 plus motion frames 60–66, then evaluates unchanged settings on still frame
00040 and motion frames 67–70. The sparse fit omits feathering; the reported
candidate metrics are recomputed at full resolution with the product-style
3-pixel box feather. This tests whether a threshold/softness fit survives later
frames in the same shot. It still does not test an independent shot or camera.

```powershell
$python = 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'
$shot = 'app/build/external-media/mango-shot-04_1a'
& $python -B app/prototypes/rfc006-natural-media-review/compare-chromakey-crossframe.py `
  $shot "$shot/chromakey-crossframe-new.json"
```

The checked run and byte-identical rerun are recorded in `specs/006-editing-effects/tasks.md`.
No candidate improved held-out soft-edge alpha MAE over the current product-style
baseline, so none was adopted. The paired alpha remains a sample-specific
technical reference and does not replace a compositor's visual sign-off.

## Natural audio scan

Run `AudioNaturalMediaReview.exe input.wav` on a 48 kHz PCM decode. The tool probes the wave layout, scans the full file with the product analyzer and writes the normal JSON report to stdout. The 2026-12-10 reference scan and its limitations are recorded in `specs/006-editing-effects/tasks.md` and `specs/006-editing-effects/external-acceptance.md`.

## Product workflow and long-input performance

`tst_naturalworkflow.qml` drives the actual project, source, preview and export
controllers through a disposable project. `tst_longworkflow.qml` creates a
ten-minute timeline with five views of the **same** authorized film, a synchronized
PCM track and a title. This is a repeatable pressure sample, not five independent
camera recordings. It checks the full-range preparation budget, cancellation,
short original/proxy preview windows and unchanged edit snapshots. A rejected
continuous ten-minute preview is a supported-range limit, not proof that a whole
ten-minute film played successfully.

`tst_naturalgreenscreen.qml` imports opt-in, ignored review clips built from the
authorized 04_1a plates: an 8-bit H.264 YUV420 three-frame clip, a 10-bit FFV1
YUV420 three-frame clip, and a contiguous 11-frame 10-bit FFV1 YUV420 clip for
source frames 60–70. The data-driven product workflow checks each clip's decoded
pixel format and bit depth, then drives the effect reference, sampled key color,
saved edit and sequence preview before sampling the visible background and
foreground. The original 16-bit RGB FFV1 test file remains beside them to
document the current rejection boundary. All review clips use explicit BT.709
conversion metadata; neither the clips nor their previews are unmodified masters
or quality sign-off. Build the clips and frame files using the provenance
recorded in `app/build/external-media/mango-shot-04_1a/` before running this test.

The contiguous review clip must retain an explicit 1:1 sample aspect ratio and
left chroma location. Rebuild it from the media directory with the fixed FFmpeg
binary; keep `setsar=1` in the filter chain and do not add an output `-aspect`
override, which changes the sample aspect ratio for this non-square frame size:

```powershell
$ffmpeg = '..\..\media-deps\ffmpeg-855357352\ffmpeg-n8.1.4-6-gb017be31ff-win64-lgpl-shared-8.1\bin\ffmpeg.exe'
& $ffmpeg -y -v error -framerate 25 -start_number 60 -i 'motion_source_%05d_srgb16.png' -frames:v 11 -an -vf 'setsar=1,setfield=prog,zscale=primariesin=bt709:transferin=iec61966-2-1:matrixin=gbr:primaries=bt709:transfer=bt709:matrix=bt709:range=limited,format=yuv420p10le,setsar=1' -c:v ffv1 -level 3 -pix_fmt yuv420p10le -color_primaries bt709 -color_trc bt709 -colorspace bt709 -color_range tv -chroma_sample_location left -fps_mode cfr -r 25 'natural-greenscreen-60-70-10bit.mkv'
& (Join-Path (Split-Path $ffmpeg) 'ffprobe.exe') -v error -count_frames -select_streams v:0 -show_entries stream=width,height,pix_fmt,chroma_location,sample_aspect_ratio,r_frame_rate,nb_read_frames -of json 'natural-greenscreen-60-70-10bit.mkv'
```

Then run FFprobe with `-count_frames` and verify `nb_read_frames=11`,
`sample_aspect_ratio=1:1`, and `chroma_location=left` before product testing. The
2026-12-11 corrected probe, media hash, test output and preview are recorded in
`natural-greenscreen-contiguous-10bit-rerun-20261211.txt` under that ignored
media directory. This workflow proves product playback integration only. The
current natural composite still has visible residual green and requires an
authorized human compositor to assess edges and acceptable quality.

Run only one Windows GUI suite at a time; several visible suites compete for
focus. Point `$testExe` at the `ProjectUiTests.exe` in the complete configured
build (the recorded run used `app/build/rfc006-recovery-serial-20261211/`).
Quote the Qt Test output argument in PowerShell so the comma remains part of
one argument:

```powershell
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_SCALE_FACTOR = '1'
$env:QML_IMPORT_PATH = 'E:\Qt\6.11.2\mingw_64\qml'
$testExe = 'app/build/rfc006-recovery-serial-20261211/ProjectUiTests.exe'
& $testExe -input app/prototypes/rfc006-natural-media-review/tst_naturalworkflow.qml -o 'app/build/natural-workflow.txt,txt'
& $testExe -input app/prototypes/rfc006-natural-media-review/tst_longworkflow.qml -o 'app/build/long-workflow.txt,txt'
& $testExe -input app/prototypes/rfc006-natural-media-review/tst_naturalgreenscreen.qml -o 'app/build/natural-greenscreen-workflow.txt,txt'
& $testExe -input app/prototypes/rfc006-natural-media-review/tst_naturalfindings.qml -o 'app/build/external-media/natural-audio-findings-distributed-20261211.txt,txt'
```

`tst_naturalfindings.qml` runs the product's full sequence-preview analysis on
twelve two-second excerpts distributed from the beginning to the end of the
12-minute normalized movie (576 frames total) and imports the associated 48 kHz
stereo PCM WAV on the sequence audio track. For every window it verifies the
48 kHz start/end sample coordinates, channel measurements, and that audio cues
can return to the imported clip. It reports each excerpt, rule count, exact
finding frame range, per-rule frame coverage, and video-analysis truncation
state. The 2026-12-11 picture-only baseline reported repeated-preview cues at
`[0,37)`, `[38,40)`, `[41,44)`, `[45,48)`, and `[17572,17620)`, plus motion-blur
risk cues at `[11201,11205)` and `[11205,11207)`. Its full log is
`app/build/external-media/rfc006-natural-finding-density-distributed-final-20261211.txt`,
with a parsed machine-readable summary at
`app/build/external-media/rfc006-natural-finding-density-distributed-final-20261211.json`.
The follow-up combined picture/audio run completed **3/3, 0 failed/skipped,
1,316.090 s** under Windows QPA. Its log and parsed summary are
`app/build/external-media/natural-audio-findings-distributed-20261211.txt` and
`app/build/external-media/natural-audio-findings-distributed-20261211.json`.
The video cues matched the prior run. Across these windows the product reported
three channel-level `full_scale` cues (two around frame 11200 and one around
14400), two `true_peak` cues (both around 11200), plus two `low_level` and two
`quiet_interval` cues in the final window. These are measurement-based listening
prompts, not confirmed clipping, missing audio, mix defects, or an audio-quality
pass.

The imported WAV contains 35,236,467 samples; the 17,620-frame video spans
35,240,000 timeline samples at 24 fps. Thus the WAV ends 3,533 samples
(73.6 ms) before the video. The final sample window includes this uncovered
tail, so these runs do not establish source A/V synchronization. Human listening
and known-offset review remain required.

The fixed FFprobe build `n8.1.4-6-gb017be31ff-20261209` reports both original
MOV streams starting at `start_pts=0`, but the MP3 audio duration is
734.093061 s versus 734.166667 s for video. The review H.264 retains a 0 start
and 734.166667 s duration; the extracted PCM duration is 734.093062 s. Full
stream probes, input hashes, and the FFprobe hash are recorded in
`app/build/external-media/natural-audio-sync-probe-20261212.json`. Matching
container start timestamps do not prove that dialogue or effects are acoustically
in sync; the metadata and audio tail still require human review.

To compare the sequence-mix measurements with the authorized source WAV without
using the product analyzer, run this PowerShell reference check from the repo
root:

```powershell
& app/prototypes/rfc006-natural-media-review/verify-natural-audio-preview.ps1
```

It checks the source SHA-256 and WAVE_FORMAT_EXTENSIBLE layout, independently
decodes each sampled PCM window, models the known 24-bit-to-16-bit preview
conversion, and compares per-channel peak/RMS plus full-scale, low-level, and
quiet-interval cue counts. All 24 channel/window peak and RMS comparisons matched
exactly; the raw-source-derived cue counts were 3 `full_scale`, 2 `low_level`,
and 2 `quiet_interval`, matching the product report. The result is
`app/build/external-media/natural-audio-source-crosscheck-20261212.json`. The
script does not reproduce the product's 4× true-peak interpolation, judge
intentional silence, or establish listening quality or A/V synchronization.

The five repeated-preview ranges were independently confirmed as identical raw
frames in the full-resolution FFmpeg decode; see
`app/build/external-media/rfc006-natural-finding-density-source-hash-20261211.json`
and `tears_of_steel_review_cfr709.framemd5`. The frame-level sampled comparison
is `app/build/external-media/rfc006-natural-finding-density-repeat-comparison-20261211.json`.
This confirms repeated frames, not whether the editorial holds are intended.
These are review cues, not confirmed defects. Counts and empty ranges on other
windows are detector-density evidence only; they do not estimate false-positive
or missed-event rates or artistic quality. A human reviewer must label the
sampled frames and compare every cue with the source before using it to assess
precision or recall.

`natural-finding-label-template.csv` has one row per sampled frame, the 24 fps
NDF timecode, product cue flags, and an objective `machineRawFrameRepeat` flag
from the complete source-resolution frame-hash comparison. Its
`productAudioCueRules` column maps the product audio report's frame ranges onto
the same rows; channel metrics and the full audio ranges remain in the JSON
summary. These are mapped report ranges, not an independently established sample
event time. In the 576 sampled
frames, the product repeated-frame cue matched this exact-hash condition with
93 true positives, zero false positives or negatives, and 483 true negatives;
the precision and recall are 1.0 for this narrowly defined condition only. The
machine result does not tell whether any hold is intended. All `truth*`,
`editorialIntent`, `requiresCorrection`, `reviewedBy`, and `notes` fields are
intentionally blank; blank means unreviewed, not “no issue.” In `truth*`, record
`1` when that visual condition exists and `0` when it does not, regardless of
whether it was intentional. Use `editorialIntent` (`intended`, `unintended`, or
`unclear`) and `requiresCorrection` (`yes`, `no`, or `unclear`) to distinguish
a real hold or motion blur from an editorial defect. Leave fields blank until
a qualified reviewer checks the source.

The film MOV's coarse time base and incomplete color tags were rejected by the
product. The successful run uses an explicitly normalized review copy,
`tears_of_steel_review_cfr709.mp4`, at 24 fps with a 1/24000 time base and explicit
Rec.709 tags, plus `tears_of_steel_48k_pcm24.wav`. This is an explicit review
interpretation of untagged color, not a verified statement about the original
movie's mastering. Keep the original rejection and the normalization provenance.
Do not weaken the product's unknown-color or verified-CFR checks to admit it.

## Human review pack

### Recovery after local build output is removed

The source media, generated reports and review page live in ignored build output.
The recovery downloader restores the original official 720p MOV and verifies its
372,178,639-byte size and pinned SHA-256 before replacing a partial download. It
uses bounded parallel HTTP ranges, checks each Content-Range, and retains partial
parts on failure. It refuses to replace a complete file with the wrong digest.
Run from the repository root with the bundled Python and fixed FFmpeg:

```powershell
$reviewPython = 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'
$reviewFfmpeg = (Get-ChildItem app/build/media-deps/ffmpeg-*/ffmpeg-*/bin/ffmpeg.exe).FullName
$reviewMedia = 'app/build/external-media'
& $reviewPython -B app/prototypes/rfc006-natural-media-review/recover-natural-review-source.py
& $reviewFfmpeg -hide_banner -v error -i "$reviewMedia/tears_of_steel_720p.mov" -map 0:v:0 -c:v copy -an -video_track_timescale 24000 -color_primaries bt709 -color_trc bt709 -colorspace bt709 -color_range tv -movflags +faststart "$reviewMedia/tears_of_steel_review_cfr709.mp4"
& $reviewFfmpeg -hide_banner -v error -i "$reviewMedia/tears_of_steel_720p.mov" -vn -ar 48000 -ac 2 -c:a pcm_s24le "$reviewMedia/tears_of_steel_48k_pcm24.wav"
& $reviewFfmpeg -hide_banner -v error -i "$reviewMedia/tears_of_steel_review_cfr709.mp4" -map 0:v:0 -an -f framemd5 "$reviewMedia/tears_of_steel_review_cfr709.framemd5"
```

The two derived files must match the digests hardcoded in the builder; these
commands reproduced both byte-for-byte on 2026-12-17. Existing files should be
verified and reused, or preserved for inspection if their digest differs. Do not
overwrite them or relax the digest check to make recovery succeed. Stop after
any nonzero tool exit code.

Run `tst_naturalfindings.qml` against the complete current product build as shown
above, choosing a new log filename. This performs actual product analysis and can
take more than twenty minutes. Then rebuild the report and *blank* human labels
from that successful log and the full-resolution frame hashes:

```powershell
& $reviewPython -B app/prototypes/rfc006-natural-media-review/prepare-natural-review-evidence.py `
  --product-log "$reviewMedia/natural-audio-findings-distributed-20261217.txt" `
  --framemd5 "$reviewMedia/tears_of_steel_review_cfr709.framemd5" `
  --output "$reviewMedia/recovery-inputs-NEW"
& $reviewPython -B app/prototypes/rfc006-natural-media-review/build-natural-review-pack.py `
  --product-report "$reviewMedia/recovery-inputs-NEW/product-summary.json" `
  --frame-audit "$reviewMedia/recovery-inputs-NEW/frame-audit.json" `
  --labels "$reviewMedia/recovery-inputs-NEW/label-template.csv" `
  --output "$reviewMedia/natural-review-pack-NEW"
& $reviewPython -B app/prototypes/rfc006-natural-media-review/serve-natural-review-pack.py `
  --root "$reviewMedia/natural-review-pack-NEW" --port 8765 --reviews-dir review-data/rfc006
```

`review-data/` is ignored by Git and sits outside disposable `app/build/` output.
Keep a separate backup of real reviewer files. The server returns the actual
saved path and preserves earlier exports; a write failure returns an error and
the page falls back to a browser download. The older pack-local `reviews/` default
remains available when `--reviews-dir` is omitted.

The 2026-12-17 page fixes JavaScript's numeric-key ordering of window IDs 10–12:
windows now follow source-frame order and audio is matched by its first frame.
Human fields restore by coordinate and both source digests; cached machine cues,
timestamps and measurements cannot overwrite the current report. Old visual
progress can migrate, while old audio progress must be reviewed again because
the old layout paired some visual cards with another audio window. The legacy
browser record is preserved under its original key. Storage quota failures are
visible and do not prevent explicit exports.

Regression commands (browser checks require Playwright and installed Edge):

```powershell
& $reviewPython -B app/prototypes/rfc006-natural-media-review/tst_review_recovery.py
& $reviewPython -B app/prototypes/rfc006-natural-media-review/tst_audit_natural_review_results.py
node app/prototypes/rfc006-natural-media-review/tst_review_page.cjs http://127.0.0.1:8765/
```

The browser test uses a separate browser context and intercepts every export; it
never writes sentinel annotations to the review server or a human evidence file.

### Build and audit

`build-natural-review-pack.py` verifies both input SHA-256 values and the existing
full-frame hash audit before producing a local review page. The generated pack
contains the exact 576 sampled-frame thumbnails, twelve H.264/AAC preview clips
with both streams starting at timeline zero, and twelve matching 48 kHz stereo
16-bit PCM playback WAVs. The reviewer page keeps the picture and sound labels separate,
records editorial intent and correction decisions, supports `unclear`, saves
progress in browser storage, and exports separate visual and audio CSV files.
The single-file A/V preview lets the browser maintain audio/video synchronization;
only a human reviewer can label sync, and the adjacent audio-only control retains
the PCM review copy. The last audio
window is short by 3,533 samples because the source PCM ends before picture.

The current recovered pack is under ignored
`app/build/external-media/natural-review-pack-20261217-r7/`. It contains
576 thumbnails, twelve 48-frame A/V previews and twelve PCM windows. The
2026-12-17 checks verified window order, protected progress restoration, every
image and media URL, and the media digests. The audit helper also passed
synthetic complete, incomplete, malformed-order and wrong-hash cases. These
checks validate the review tool only; they do not provide human labels. The
older `natural-review-pack-20261212-final-r6/` path is historical and is missing
from the current workspace. To generate a fresh pack from the repository root,
first prepare the recovery inputs above, then use a new output directory
(the builder refuses to overwrite an existing one):

```powershell
& 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe' `
  app/prototypes/rfc006-natural-media-review/build-natural-review-pack.py `
  --product-report app/build/external-media/recovery-inputs-20261217/product-summary.json `
  --frame-audit app/build/external-media/recovery-inputs-20261217/frame-audit.json `
  --labels app/build/external-media/recovery-inputs-20261217/label-template.csv `
  --output app/build/external-media/natural-review-pack-review-02
```

Serve that directory on loopback so browser storage and relative media files work;
the review server saves each CSV or progress export outside the pack without
overwriting earlier submissions:

```powershell
& 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe' `
  app/prototypes/rfc006-natural-media-review/serve-natural-review-pack.py `
  --root app/build/external-media/natural-review-pack-review-02 --port 8765 `
  --reviews-dir review-data/rfc006
```

Open `http://127.0.0.1:8765/`, then attach the saved files under `review-data/rfc006/` to
the manual acceptance record. A generated pack or blank template is
not review evidence; unchecked frames and windows stay unknown.

After a reviewer has exported both CSV files, audit their source hashes, row
order, allowed labels, completion and sample-only cue comparisons. Choose a new
output path each time; the script refuses to overwrite an existing report:

```powershell
& 'C:/Users/Admin/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe' `
  app/prototypes/rfc006-natural-media-review/audit-natural-review-results.py `
  --pack app/build/external-media/natural-review-pack-20261217-r7 `
  --visual review-data/rfc006/natural-finding-labels-reviewed-REPLACE.csv `
  --audio review-data/rfc006/natural-audio-window-labels-reviewed-REPLACE.csv `
  --output review-data/rfc006/natural-review-audit-NEW.json
```

The browser server saves timestamped filenames; replace the two CSV paths with
the actual saved names. `tst_audit_natural_review_results.py` covers blank and
complete labels, confusion counts, malformed ordering, invalid labels and
source-hash mismatch. Audit completion requires labels and a reviewer on every
row. Even complete labels cover only the authorized 576-frame sample and 12
audio windows; the JSON report does not make an RFC-006 acceptance decision.

For the six-second output, independently decode all video/audio and compare the
container presentation duration with decoded samples. AAC may expose trailing
padding in raw decoding: record that raw count separately, then apply
`atrim=end_sample=288000` when verifying the selected 6 s presentation at 48 kHz.

## Local runtime package audit

`audit-runtime.py` stages the current product and workers, runs Qt's deployment
scanner, copies upstream license/SBOM review materials, recursively checks PE
imports and runs the bundled FFmpeg/FFprobe with a system-only PATH. Its output
directory must be new so an older package cannot count as fresh evidence. It
also copies the generated `SceneForge` QML module; deploying Qt's QML imports
alone is insufficient for `loadFromModule("SceneForge", "Main")`.

```powershell
python audit-runtime.py --build ../../build --qt E:/Qt/6.11.2/mingw_64 --toolchain E:/Qt/Tools/mingw1310_64/bin --output ../../build/runtime-review-new
```

Inspect `manifest.json`, `windeployqt.log` and the CLI build-configuration logs.
This is a local dependency and CLI check on the development host. It does not
claim a clean Windows installation, complete GUI/device acceptance, or final
license clearance. The manifest explicitly leaves those conclusions false.

```powershell
python smoke-product-startup.py --bundle ../../build/runtime-review-new/bundle --output ../../build/runtime-review-new/app-startup-smoke
```

The product startup smoke uses the packaged Windows QPA plugin, a fresh user
profile, and a PATH limited to the staged bundle and Windows system folders.
It relies on the bundle's `qt.conf` for QML imports without overriding
`QML_IMPORT_PATH`. It hides the app window after verifying that one was created,
waits 12 seconds, then closes it. The report retains the startup log and any QML
runtime errors. `qmlRuntimeErrorCount` counts log lines and
`qmlRuntimeErrorUniqueCount` counts distinct file/line/message entries; a live
window is not a warning-free UI result. It is a
development-host startup check, not clean-machine or manual device acceptance.

`smoke-runtime.py --bundle <bundle> --input <review.mp4> --output <new-folder>`
additionally runs the staged media worker's stream inventory, complete video
probe and first-frame extraction, validates the PNG receipt, and fully decodes
video and audio with the staged FFmpeg. Each subprocess receives only its own
runtime directory and Windows system directories on PATH. This also remains a
development-host check. `sample-memory.ps1` records the selected `ProjectUiTests`
process and its direct workers at two-second intervals; it does not measure GPU
memory, thermals, every allocation peak or whole-system memory.
