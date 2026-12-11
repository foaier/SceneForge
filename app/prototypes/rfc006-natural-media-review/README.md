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

Run only one Windows GUI suite at a time; several visible suites compete for
focus. Quote the Qt Test output argument in PowerShell so the comma remains part
of one argument:

```powershell
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_SCALE_FACTOR = '1'
& app/build/ProjectUiTests.exe -input app/prototypes/rfc006-natural-media-review/tst_naturalworkflow.qml -o 'app/build/natural-workflow.txt,txt'
& app/build/ProjectUiTests.exe -input app/prototypes/rfc006-natural-media-review/tst_longworkflow.qml -o 'app/build/long-workflow.txt,txt'
```

The film MOV's coarse time base and incomplete color tags were rejected by the
product. The successful run uses an explicitly normalized review copy,
`tears_of_steel_review_cfr709.mp4`, at 24 fps with a 1/24000 time base and explicit
Rec.709 tags, plus `tears_of_steel_48k_pcm24.wav`. This is an explicit review
interpretation of untagged color, not a verified statement about the original
movie's mastering. Keep the original rejection and the normalization provenance.
Do not weaken the product's unknown-color or verified-CFR checks to admit it.

For the six-second output, independently decode all video/audio and compare the
container presentation duration with decoded samples. AAC may expose trailing
padding in raw decoding: record that raw count separately, then apply
`atrim=end_sample=288000` when verifying the selected 6 s presentation at 48 kHz.

## Local runtime package audit

`audit-runtime.py` stages the current product and workers, runs Qt's deployment
scanner, copies upstream license/SBOM review materials, recursively checks PE
imports and runs the bundled FFmpeg/FFprobe with a system-only PATH. Its output
directory must be new so an older package cannot count as fresh evidence.

```powershell
python audit-runtime.py --build ../../build --qt E:/Qt/6.11.2/mingw_64 --toolchain E:/Qt/Tools/mingw1310_64/bin --output ../../build/runtime-review-new
```

Inspect `manifest.json`, `windeployqt.log` and the CLI build-configuration logs.
This is a local dependency and CLI check on the development host. It does not
claim a clean Windows installation, complete GUI/device acceptance, or final
license clearance. The manifest explicitly leaves those conclusions false.

`smoke-runtime.py --bundle <bundle> --input <review.mp4> --output <new-folder>`
additionally runs the staged media worker's stream inventory, complete video
probe and first-frame extraction, validates the PNG receipt, and fully decodes
video and audio with the staged FFmpeg. Each subprocess receives only its own
runtime directory and Windows system directories on PATH. This also remains a
development-host check. `sample-memory.ps1` records the selected `ProjectUiTests`
process and its direct workers at two-second intervals; it does not measure GPU
memory, thermals, every allocation peak or whole-system memory.
