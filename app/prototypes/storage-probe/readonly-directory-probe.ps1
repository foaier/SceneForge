param(
    [string]$QtRoot = 'E:\Qt\6.11.2\mingw_64',
    [string]$CompilerBin = 'E:\Program Files\mingw64\bin'
)

$ErrorActionPreference = 'Stop'

$tempBase = [System.IO.Path]::GetFullPath([System.IO.Path]::GetTempPath())
$probeRoot = Join-Path $tempBase ([System.Guid]::NewGuid().ToString('N'))
$targetDirectory = Join-Path $probeRoot 'denied'
$libraryDirectory = Join-Path $probeRoot 'library'
$databasePath = Join-Path $targetDirectory 'project.sqlite'
$probeExecutable = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\build\storage-probe\SceneForgeStorageProbe.exe'))
$projectTestsExecutable = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\build\ProjectStorageTests.exe'))
$identity = [System.Security.Principal.WindowsIdentity]::GetCurrent().Name
$denyEntry = "${identity}:(OI)(CI)(W)"
$fixturePath = $null

if (-not $probeRoot.StartsWith($tempBase, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw 'The temporary probe path is outside the system temporary directory.'
}

New-Item -ItemType Directory -Path $targetDirectory -Force | Out-Null
try {
    & icacls.exe $targetDirectory /deny $denyEntry | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw 'Could not apply the temporary read-only ACL.'
    }

    $env:PATH = "$QtRoot\bin;$CompilerBin;$env:PATH"
    $env:QT_PLUGIN_PATH = "$QtRoot\plugins"
    & $probeExecutable --create-probe $databasePath
    if ($LASTEXITCODE -eq 0) {
        throw 'The database was unexpectedly writable under a deny-write ACL.'
    }

    & $projectTestsExecutable --expect-create-failure $targetDirectory
    if ($LASTEXITCODE -ne 0) {
        throw 'The project workflow did not report the write-denied directory failure.'
    }

    New-Item -ItemType Directory -Path $libraryDirectory -Force | Out-Null
    $fixturePath = (& $projectTestsExecutable --create-acl-fixture $libraryDirectory | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrWhiteSpace($fixturePath)) {
        throw 'Could not create the project used for the read-only ACL open check.'
    }
    $fixturePath = [System.IO.Path]::GetFullPath($fixturePath)
    $fixturePrefix = $probeRoot.TrimEnd([System.IO.Path]::DirectorySeparatorChar) + [System.IO.Path]::DirectorySeparatorChar
    if (-not $fixturePath.StartsWith($fixturePrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw 'The ACL fixture resolved outside the temporary probe directory.'
    }
    & icacls.exe $fixturePath /deny $denyEntry /T /C | Out-Null
    if ($LASTEXITCODE -ne 0) {
        throw 'Could not apply the temporary read-only ACL to the existing project.'
    }
    try {
        & $projectTestsExecutable --expect-open-failure $libraryDirectory $fixturePath
        if ($LASTEXITCODE -ne 0) {
            throw 'The existing project did not report a write-denied open failure.'
        }
    }
    finally {
        & icacls.exe $fixturePath /remove:d $identity /T /C | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw 'Could not remove the temporary project ACL.'
        }
    }
    & $projectTestsExecutable --expect-open-success $libraryDirectory $fixturePath
    if ($LASTEXITCODE -ne 0) {
        throw 'The project content could not be reopened after restoring its ACL.'
    }

    Write-Output 'PASS: create/open write-denied paths fail visibly and saved project content survives ACL restoration.'
}
finally {
    & icacls.exe $targetDirectory /remove:d $identity /T /C | Out-Null
    if ($fixturePath -and (Test-Path -LiteralPath $fixturePath)) {
        & icacls.exe $fixturePath /remove:d $identity /T /C | Out-Null
    }
    Remove-Item -LiteralPath $probeRoot -Recurse -Force -ErrorAction SilentlyContinue
}
