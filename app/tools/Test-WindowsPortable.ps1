param(
    [Parameter(Mandatory = $true)][string]$BundleDirectory,
    [Parameter(Mandatory = $true)][string]$EvidenceDirectory,
    [switch]$StartupOnly
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$bundle = (Resolve-Path -LiteralPath $BundleDirectory).Path
$evidence = [IO.Path]::GetFullPath($EvidenceDirectory)
New-Item -ItemType Directory -Path $evidence -Force | Out-Null
$manifest = Get-Content -LiteralPath (Join-Path $bundle 'package-manifest.json') -Raw | ConvertFrom-Json
foreach ($entry in $manifest.files) {
    $path = [IO.Path]::GetFullPath((Join-Path $bundle $entry.path))
    if (!$path.StartsWith($bundle + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Manifest path escaped bundle' }
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) { throw "Bundle file changed: $($entry.path)" }
}
$names = @('PATH', 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_QPA_PLATFORM', 'QT_QUICK_CONTROLS_STYLE', 'QT_FORCE_STDERR_LOGGING', 'SCENEFORGE_FFMPEG_EXECUTABLE')
$previous = @{}
foreach ($name in $names) { $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
try {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $null, 'Process') }
    $env:PATH = $env:WINDIR + '/System32;' + $env:WINDIR
    $env:QT_QPA_PLATFORM = 'offscreen'
    $env:QT_FORCE_STDERR_LOGGING = '1'
    $startupError = Join-Path $evidence 'application-startup-stderr.txt'
    $startupOutput = Join-Path $evidence 'application-startup-stdout.txt'
    $process = Start-Process -FilePath (Join-Path $bundle 'SceneForge.exe') -WorkingDirectory $bundle -WindowStyle Hidden -PassThru -RedirectStandardError $startupError -RedirectStandardOutput $startupOutput
    try {
        Start-Sleep -Seconds 3
        $process.Refresh()
        if ($process.HasExited) { throw "Application exited during startup: $($process.ExitCode)" }
        $qtModules = @($process.Modules | Where-Object { $_.ModuleName -match '^Qt6.*\.dll$' })
        if (!$qtModules.Count) { throw 'No bundled Qt module was observed' }
        foreach ($module in $qtModules) {
            if (!$module.FileName.StartsWith($bundle + '\', [StringComparison]::OrdinalIgnoreCase)) { throw "External Qt runtime loaded: $($module.FileName)" }
        }
        $qtModules | Select-Object ModuleName, FileName | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $evidence 'application-loaded-qt.json') -Encoding UTF8
        if ((Get-Content -LiteralPath $startupError -Raw) -match 'failed to load|is not installed|ReferenceError|TypeError|qrc:.*Error|Could not find.*plugin|application failed to start') { throw 'Application startup reported runtime errors' }
    } finally {
        # This is the newly started idle smoke-test instance, never a user instance.
        $process.Refresh()
        if (!$process.HasExited) { Stop-Process -Id $process.Id }
    }
    & (Join-Path $bundle 'ContentCredentialTests.exe') *> (Join-Path $evidence 'credential.txt')
    if ($LASTEXITCODE -ne 0) { throw "Packaged C2PA verification failed: $LASTEXITCODE" }
    if ($StartupOnly) { Write-Output 'Portable startup and C2PA passed with a system-only PATH.'; return }
    foreach ($suite in @('tst_trustrights', 'tst_privacyrecords', 'tst_trustrisk', 'tst_projectpackage', 'tst_sequenceexport')) {
        $inputFile = Join-Path $bundle "validation/tests/qml/$suite.qml"
        $log = Join-Path $evidence "$suite.txt"
        & (Join-Path $bundle 'ProjectUiTests.exe') -input $inputFile -o "$log,txt" *> (Join-Path $evidence "$suite-runner.txt")
        if ($LASTEXITCODE -ne 0) { throw "Packaged workflow failed: $suite ($LASTEXITCODE)" }
    }
    # Test screenshots and outputs are runtime evidence, never immutable inputs.
    # Verify every shipped file again after the workflows to detect mutations.
    foreach ($entry in $manifest.files) {
        $path = Join-Path $bundle $entry.path
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) {
            throw "Packaged file changed during validation: $($entry.path)"
        }
    }
    Write-Output "Portable startup, C2PA, rights, privacy, risks, package and actual delivery passed with a system-only PATH. Verified $($manifest.files.Count) manifest files before and after workflows."
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process') }
}
