param(
    [Parameter(Mandatory)][int]$ReviewProcessId,
    [Parameter(Mandatory)][string]$OutputPath
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutputPath) { throw 'Use a new output path for each review.' }
$review = Get-Process -Id $ReviewProcessId -ErrorAction Stop
if ($review.ProcessName -ne 'ProjectUiTests') { throw 'Expected the review test process.' }
$reviewStart = $review.StartTime
while ($true) {
    $review = Get-Process -Id $ReviewProcessId -ErrorAction SilentlyContinue
    if (-not $review -or $review.StartTime -ne $reviewStart) { break }
    $processes = @(Get-CimInstance Win32_Process | Where-Object {
        $_.ProcessId -eq $ReviewProcessId -or $_.ParentProcessId -eq $ReviewProcessId
    })
    $now = (Get-Date).ToUniversalTime().ToString('o')
    foreach ($item in $processes) {
        $process = Get-Process -Id $item.ProcessId -ErrorAction SilentlyContinue
        if (-not $process) { continue }
        [pscustomobject]@{
            time = $now
            pid = $process.Id
            name = $process.ProcessName
            workingBytes = $process.WorkingSet64
            privateBytes = $process.PrivateMemorySize64
            peakWorkingBytes = $process.PeakWorkingSet64
            cpuSeconds = $process.CPU
        } | Export-Csv -LiteralPath $OutputPath -Append -Encoding UTF8
    }
    Start-Sleep -Seconds 2
}
