param(
    [string]$WavePath = "app/build/external-media/tears_of_steel_48k_pcm24.wav",
    [string]$ProductSummaryPath = "app/build/external-media/natural-audio-findings-distributed-20261211.json",
    [string]$OutputPath = "app/build/external-media/natural-audio-source-crosscheck-20261212.json",
    [double]$MeasurementTolerance = 0.000002
)

$ErrorActionPreference = 'Stop'

if (-not ('SceneForgeNaturalAudioAudit.Pcm24' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Text;

namespace SceneForgeNaturalAudioAudit {
    public sealed class ChannelStats {
        public double Peak { get; set; }
        public double Rms { get; set; }
        public long FullScaleSamples { get; set; }
        public long LongestQuietRun { get; set; }
        public long LongestQuietStart { get; set; }
    }

    public sealed class WaveLayout {
        public long DataOffset { get; set; }
        public long DataBytes { get; set; }
        public long FrameCount { get; set; }
        public int Channels { get; set; }
        public int SampleRate { get; set; }
        public int BitsPerSample { get; set; }
        public int FrameBytes { get; set; }
    }

    public static class Pcm24 {
        public static WaveLayout ReadLayout(string path) {
            using (var stream = File.OpenRead(path))
            using (var reader = new BinaryReader(stream, Encoding.ASCII, true)) {
                if (stream.Length < 12 || Encoding.ASCII.GetString(reader.ReadBytes(4)) != "RIFF")
                    throw new InvalidDataException("Input is not a RIFF/WAVE file.");
                var riffBytes = reader.ReadUInt32();
                if (Encoding.ASCII.GetString(reader.ReadBytes(4)) != "WAVE" || (long)riffBytes + 8 != stream.Length)
                    throw new InvalidDataException("RIFF/WAVE size or signature is invalid.");

                var layout = new WaveLayout();
                var hasFormat = false;
                var hasData = false;
                while (stream.Position + 8 <= stream.Length) {
                    var id = Encoding.ASCII.GetString(reader.ReadBytes(4));
                    var bytes = reader.ReadUInt32();
                    var begin = stream.Position;
                    if ((long)bytes > stream.Length - begin)
                        throw new InvalidDataException("WAV chunk exceeds file bounds.");
                    if (id == "fmt ") {
                        if (hasFormat || bytes < 16)
                            throw new InvalidDataException("WAV format chunk is duplicate or truncated.");
                        var format = reader.ReadBytes(checked((int)bytes));
                        var tag = BitConverter.ToUInt16(format, 0);
                        layout.Channels = BitConverter.ToUInt16(format, 2);
                        layout.SampleRate = checked((int)BitConverter.ToUInt32(format, 4));
                        layout.FrameBytes = BitConverter.ToUInt16(format, 12);
                        layout.BitsPerSample = BitConverter.ToUInt16(format, 14);
                        var canonicalPcm = tag == 1 && bytes == 16;
                        var extensiblePcm = false;
                        if (tag == 0xfffe && bytes == 40 && BitConverter.ToUInt16(format, 16) == 22) {
                            var validBits = BitConverter.ToUInt16(format, 18);
                            var channelMask = BitConverter.ToUInt32(format, 20);
                            var pcmSubtype = new byte[] { 1, 0, 0, 0, 0, 0, 16, 0, 128, 0, 0, 170, 0, 56, 155, 113 };
                            var subtypeMatches = true;
                            for (var i = 0; i < pcmSubtype.Length; ++i)
                                subtypeMatches = subtypeMatches && format[24 + i] == pcmSubtype[i];
                            extensiblePcm = subtypeMatches && validBits == 24 && channelMask == 3;
                        }
                        if (!canonicalPcm && !extensiblePcm)
                            throw new InvalidDataException("Only stereo 24-bit integer PCM WAV is accepted by this reference check.");
                        hasFormat = true;
                    } else if (id == "data") {
                        if (hasData || bytes == 0)
                            throw new InvalidDataException("WAV data chunk is duplicate or empty.");
                        layout.DataOffset = begin;
                        layout.DataBytes = bytes;
                        hasData = true;
                    }
                    stream.Position = begin + bytes + (bytes & 1);
                }
                if (!hasFormat || !hasData || layout.Channels != 2 || layout.SampleRate != 48000
                    || layout.BitsPerSample != 24 || layout.FrameBytes != 6 || layout.DataBytes % layout.FrameBytes != 0)
                    throw new InvalidDataException("Expected stereo 48 kHz 24-bit PCM WAV layout was not found.");
                layout.FrameCount = layout.DataBytes / layout.FrameBytes;
                return layout;
            }
        }

        private static double Decode24(byte low, byte middle, byte high) {
            var raw = low | (middle << 8) | (high << 16);
            var signed = (raw & 0x800000) != 0 ? raw | unchecked((int)0xff000000) : raw;
            return signed / 8388608.0;
        }

        public static ChannelStats[] AnalyzeWindow(string path, WaveLayout layout, long firstSample, long endSample) {
            if (firstSample < 0 || endSample <= firstSample || firstSample >= layout.FrameCount)
                throw new ArgumentOutOfRangeException("Window is outside the source WAV.");
            var frameCount = endSample - firstSample;
            var availableEnd = Math.Min(endSample, layout.FrameCount);
            var availableFrames = availableEnd - firstSample;
            var bytes = checked((int)(availableFrames * layout.FrameBytes));
            var samples = new byte[bytes];
            using (var stream = File.OpenRead(path)) {
                stream.Position = checked(layout.DataOffset + firstSample * layout.FrameBytes);
                var read = 0;
                while (read < samples.Length) {
                    var count = stream.Read(samples, read, samples.Length - read);
                    if (count <= 0) throw new EndOfStreamException("WAV sample window ended early.");
                    read += count;
                }
            }

            var peak = new double[2];
            var squares = new double[2];
            var fullScale = new long[2];
            var quietRun = new long[2];
            var quietStart = new long[2];
            var longestRun = new long[2];
            var longestStart = new long[2];
            var positiveRail = 32767.0 / 32768.0;
            for (long frame = 0; frame < frameCount; ++frame) {
                for (var channel = 0; channel < 2; ++channel) {
                    double value = 0;
                    if (frame < availableFrames) {
                        var offset = checked((int)(frame * layout.FrameBytes + channel * 3));
                        value = Decode24(samples[offset], samples[offset + 1], samples[offset + 2]);
                    }
                    value = Math.Round(Math.Max(-1.0, Math.Min(positiveRail, value)) * 32768.0,
                        MidpointRounding.AwayFromZero) / 32768.0;
                    var absolute = Math.Abs(value);
                    if (absolute > peak[channel]) peak[channel] = absolute;
                    squares[channel] += value * value;
                    if ((value > 0 && value >= positiveRail) || value <= -1) ++fullScale[channel];
                    if (absolute <= .001) {
                        if (quietRun[channel] == 0) quietStart[channel] = firstSample + frame;
                        ++quietRun[channel];
                        if (quietRun[channel] > longestRun[channel]) {
                            longestRun[channel] = quietRun[channel];
                            longestStart[channel] = quietStart[channel];
                        }
                    } else quietRun[channel] = 0;
                }
            }
            var result = new ChannelStats[2];
            for (var channel = 0; channel < 2; ++channel) {
                result[channel] = new ChannelStats {
                    Peak = peak[channel],
                    Rms = Math.Sqrt(squares[channel] / frameCount),
                    FullScaleSamples = fullScale[channel],
                    LongestQuietRun = longestRun[channel],
                    LongestQuietStart = longestStart[channel]
                };
            }
            return result;
        }
    }
}
'@
}

$wav = (Resolve-Path -LiteralPath $WavePath).Path
$summaryFile = (Resolve-Path -LiteralPath $ProductSummaryPath).Path
$layout = [SceneForgeNaturalAudioAudit.Pcm24]::ReadLayout($wav)
$expectedHash = '8b8482ed217f251da8e6b03e9888e2fb8422a27f098f1ab8d324905626ecfc45'
$actualHash = (Get-FileHash -LiteralPath $wav -Algorithm SHA256).Hash.ToLowerInvariant()
if ($actualHash -ne $expectedHash) { throw "Authorized review WAV SHA-256 mismatch: $actualHash" }
if ($layout.FrameCount -ne 35236467) { throw "Unexpected PCM sample count: $($layout.FrameCount)" }

$product = Get-Content -LiteralPath $summaryFile -Raw | ConvertFrom-Json
if ($product.audioSourceSamples -ne $layout.FrameCount -or $product.audioExcerpts.Count -ne 12)
    { throw 'Product summary does not match this source WAV or expected twelve windows.' }

$derivedCounts = [ordered]@{ full_scale = 0; low_level = 0; quiet_interval = 0 }
$windows = @()
foreach ($excerpt in $product.audioExcerpts) {
    $firstFrame = [long]$excerpt.firstFrame
    $endFrame = [long]$excerpt.endFrame
    $firstSample = $firstFrame * 2000
    $endSample = $endFrame * 2000
    if ([long]$excerpt.firstSample -ne $firstSample -or [long]$excerpt.endSample -ne $endSample)
        { throw "Product sample coordinates do not map to 24 fps frame range [$firstFrame,$endFrame)." }
    $reference = [SceneForgeNaturalAudioAudit.Pcm24]::AnalyzeWindow($wav, $layout, $firstSample, $endSample)
    $channelResults = @()
    for ($channelIndex = 0; $channelIndex -lt 2; ++$channelIndex) {
        $measured = $excerpt.channels[$channelIndex]
        $source = $reference[$channelIndex]
        $peakDifference = [Math]::Abs([double]$measured.peak - $source.Peak)
        $rmsDifference = [Math]::Abs([double]$measured.rms - $source.Rms)
        if ($peakDifference -gt $MeasurementTolerance -or $rmsDifference -gt $MeasurementTolerance) {
            throw "Channel $channelIndex [$firstFrame,$endFrame) differs from raw PCM: peak Δ=$peakDifference, RMS Δ=$rmsDifference."
        }
        if ($source.FullScaleSamples -gt 0) { ++$derivedCounts.full_scale }
        if ($source.Peak -gt 0 -and $source.Rms -lt [Math]::Pow(10, -50.0 / 20.0)) { ++$derivedCounts.low_level }
        if ($source.Peak -gt 0 -and $source.LongestQuietRun -ge 48000) { ++$derivedCounts.quiet_interval }
        $channelResults += [ordered]@{
            label = [string]$measured.label
            referencePreviewPeak = $source.Peak
            productPeak = [double]$measured.peak
            peakAbsDifference = $peakDifference
            referencePreviewRms = $source.Rms
            productRms = [double]$measured.rms
            rmsAbsDifference = $rmsDifference
            fullScaleSamples = $source.FullScaleSamples
            longestQuietRunSamples = $source.LongestQuietRun
            longestQuietStartSample = $source.LongestQuietStart
        }
    }
    $windows += [ordered]@{
        firstFrame = $firstFrame
        endFrame = $endFrame
        firstSample = $firstSample
        endSample = $endSample
        channelComparisons = $channelResults
    }
}

foreach ($rule in $derivedCounts.Keys) {
    $productCount = [int]$product.audioFindingsByRule.$rule
    if ($productCount -ne $derivedCounts[$rule])
        { throw "$rule cue count mismatch: product=$productCount, raw PCM=$($derivedCounts[$rule])." }
}

$result = [ordered]@{
    source = [ordered]@{
        path = $wav
        sha256 = $actualHash
        sampleRate = $layout.SampleRate
        channels = $layout.Channels
        bitsPerSample = $layout.BitsPerSample
        frameCount = $layout.FrameCount
    }
    productReport = $summaryFile
    productVideoTimelineSamples = [long]$product.videoPresentationSamples
    productAudioEndsBeforeVideoSamples = [long]$product.audioEndsBeforeVideoBySamples
    measurementTolerance = $MeasurementTolerance
    verifiedRuleCounts = $derivedCounts
    productTruePeakCueCount = [int]$product.audioFindingsByRule.true_peak
    truePeakNote = 'The independent source check models the one-track 24-bit PCM to 16-bit sequence-preview conversion before comparing sample peak, RMS, full-scale, low-level and quiet-interval rules. It does not independently reproduce the product 4x true-peak interpolation or make a listening-quality judgment.'
    windows = $windows
}
$destination = [System.IO.Path]::GetFullPath($OutputPath)
$directory = [System.IO.Path]::GetDirectoryName($destination)
if (-not (Test-Path -LiteralPath $directory)) { throw "Output directory does not exist: $directory" }
$json = $result | ConvertTo-Json -Depth 16
[System.IO.File]::WriteAllText($destination, $json, [System.Text.UTF8Encoding]::new($false))
Write-Output "Independent raw-PCM comparison passed for $($windows.Count) windows: peak/RMS within $MeasurementTolerance; full_scale/low_level/quiet_interval counts match."
Write-Output "Result: $destination"
