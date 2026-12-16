param(
    [Parameter(Mandatory = $true)][string]$BuildDirectory,
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [Parameter(Mandatory = $true)][string]$QtDirectory,
    [Parameter(Mandatory = $true)][string]$ToolchainDirectory,
    [switch]$IncludeValidationHarness
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$sourceRoot = Split-Path $PSScriptRoot -Parent
$buildRoot = (Resolve-Path -LiteralPath $BuildDirectory).Path
$qtRoot = (Resolve-Path -LiteralPath $QtDirectory).Path
$toolchainRoot = (Resolve-Path -LiteralPath $ToolchainDirectory).Path
$outputRoot = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $outputRoot) { throw 'OutputDirectory must be new; existing packages are never overwritten.' }

function Copy-Required([string]$Source, [string]$Destination) {
    if (!(Test-Path -LiteralPath $Source)) { throw "Required runtime or notice is missing: $Source" }
    Copy-Item -LiteralPath $Source -Destination $Destination -Recurse
}
function Write-Utf8([string]$Path, [string]$Text) {
    [IO.File]::WriteAllText($Path, $Text, [Text.UTF8Encoding]::new($false))
}
function Cache-Path([string]$Name) {
    $line = Get-Content -LiteralPath (Join-Path $buildRoot 'CMakeCache.txt') | Where-Object { $_ -match "^${Name}:[^=]+=" } | Select-Object -First 1
    if (!$line) { throw "Build cache has no $Name" }
    return ($line -split '=', 2)[1]
}

New-Item -ItemType Directory -Path $outputRoot | Out-Null
foreach ($name in @('SceneForge.exe', 'SceneForgeDocumentWorker.exe', 'SceneForgeExportWorker.exe', 'pdfium.dll',
                    'media-probe', 'media-processing', 'sequence-engine', 'sequence-video', 'sequence-export',
                    'sequence-motion', 'content-credentials', 'licenses')) {
    Copy-Required (Join-Path $buildRoot $name) $outputRoot
}
$c2pa = Join-Path $outputRoot 'content-credentials/c2patool.exe'
if ((Get-FileHash -LiteralPath $c2pa -Algorithm SHA256).Hash.ToLowerInvariant() -ne '83977351b9fb8c2ff662efca60e316bf7e69ffd547a721103c0c252cd69a6b51') {
    throw 'The packaged c2patool does not match the pinned, reviewed binary.'
}

$originalPath = $env:PATH
try {
    $env:PATH = (Join-Path $qtRoot 'bin') + ';' + (Join-Path $toolchainRoot 'bin') + ';' + $originalPath
    # SceneForge uses SQLite only. Other SDK SQL plugins require unrelated
    # database clients and must not turn into broken optional runtime imports.
    $deployArguments = @('--release', '--compiler-runtime', '--no-translations', '--skip-plugin-types', 'sqldrivers', '--qmldir', (Join-Path $sourceRoot 'qml'), '--dir', $outputRoot)
    & (Join-Path $qtRoot 'bin/windeployqt.exe') @deployArguments (Join-Path $outputRoot 'SceneForge.exe')
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed: $LASTEXITCODE" }
    if ($IncludeValidationHarness) {
        foreach ($name in @('ProjectUiTests.exe', 'ContentCredentialTests.exe')) {
            Copy-Required (Join-Path $buildRoot $name) $outputRoot
        }
        & (Join-Path $qtRoot 'bin/windeployqt.exe') @deployArguments --qmldir (Join-Path $sourceRoot 'tests/qml') (Join-Path $outputRoot 'ProjectUiTests.exe')
        if ($LASTEXITCODE -ne 0) { throw "Validation harness deployment failed: $LASTEXITCODE" }
        Copy-Required (Join-Path $qtRoot 'plugins/platforms/qoffscreen.dll') (Join-Path $outputRoot 'platforms')
        $validationRoot = Join-Path $outputRoot 'validation'
        New-Item -ItemType Directory -Path (Join-Path $validationRoot 'tests') -Force | Out-Null
        Copy-Required (Join-Path $sourceRoot 'qml') $validationRoot
        foreach ($name in @('qml', 'native', 'fixtures')) {
            Copy-Required (Join-Path $sourceRoot "tests/$name") (Join-Path $validationRoot 'tests')
        }
    }
} finally { $env:PATH = $originalPath }

New-Item -ItemType Directory -Path (Join-Path $outputRoot 'sqldrivers') -Force | Out-Null
Copy-Required (Join-Path $qtRoot 'plugins/sqldrivers/qsqlite.dll') (Join-Path $outputRoot 'sqldrivers')
foreach ($name in @('media-probe', 'sequence-engine', 'sequence-video', 'sequence-export', 'sequence-motion')) {
    Write-Utf8 (Join-Path $outputRoot "$name/qt.conf") "[Paths]`nPrefix=.`nPlugins=.`n"
}

# qt.conf prevents a relocatable package from falling back to its development SDK.
Write-Utf8 (Join-Path $outputRoot 'qt.conf') "[Paths]`nPrefix=.`nPlugins=.`nQmlImports=qml`n"
$qtNotices = Join-Path $outputRoot 'licenses/qt'
New-Item -ItemType Directory -Path $qtNotices | Out-Null
Copy-Required (Join-Path $qtRoot 'sbom') $qtNotices
$qtLicenseRoot = Join-Path (Split-Path (Split-Path $qtRoot -Parent) -Parent) 'Licenses'
Copy-Required $qtLicenseRoot (Join-Path $qtNotices 'license-texts')
Copy-Required (Join-Path $toolchainRoot 'licenses') (Join-Path $outputRoot 'licenses/toolchain')
$opencvRoot = Cache-Path 'SCENEFORGE_OPENCV_PREFIX'
Copy-Required (Join-Path $opencvRoot 'etc/licenses') (Join-Path $outputRoot 'licenses/opencv-embedded')
$mltSource = Cache-Path 'SCENEFORGE_MLT_SOURCE'
foreach ($name in @('COPYING', 'COPYING.GPL')) {
    $candidate = Join-Path $mltSource $name
    if (Test-Path -LiteralPath $candidate) { Copy-Required $candidate (Join-Path $outputRoot "licenses/media/MLT-$name") }
}
Get-Content -LiteralPath (Join-Path $buildRoot 'CMakeCache.txt') | Where-Object { $_ -match '^SCENEFORGE_|^CMAKE_BUILD_TYPE:' } |
    Set-Content -LiteralPath (Join-Path $outputRoot 'licenses/build-configuration.txt') -Encoding UTF8

Write-Utf8 (Join-Path $outputRoot 'README.txt') @'
SceneForge Windows x64 portable engineering build

Run SceneForge.exe. Keep all worker directories, Qt plugins, qt.conf and notices together.
Projects remain in the local library selected in the application. No external generation
service or network connection is required for local editing, preview and export.

package-manifest.json records the exact shipped files and SHA-256 values. licenses/qt/sbom
contains the vendor module and source SBOMs; licenses/toolchain contains compiler runtime
notices. The upstream notices describe licensing conditions, not legal certification.
This engineering bundle has not been approved for public distribution or code signed.
Validation harnesses, when requested, use temporary libraries and synthetic/official fixtures.
'@

$files = @(Get-ChildItem -LiteralPath $outputRoot -File -Recurse | Sort-Object FullName | ForEach-Object {
    [ordered]@{ path = $_.FullName.Substring($outputRoot.Length + 1).Replace('\', '/'); bytes = $_.Length;
        sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant() }
})
$manifest = [ordered]@{ schema = 'sceneforge.windows-package.v1'; product = 'SceneForge'; architecture = 'x64';
    purpose = 'local-engineering-acceptance'; validationHarness = [bool]$IncludeValidationHarness;
    legalDistributionApproval = 'not_claimed'; files = $files }
Write-Utf8 (Join-Path $outputRoot 'package-manifest.json') ($manifest | ConvertTo-Json -Depth 8)
Write-Output "Portable bundle created: $outputRoot ($($files.Count) files)"
