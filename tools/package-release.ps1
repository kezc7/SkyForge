# SPDX-License-Identifier: GPL-3.0-or-later
param(
    [string]$Version = '2.0.0',
    [string]$Config = 'Release'
)
$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$buildDir = Join-Path $repo "build\$Config"
$stageDir = Join-Path $repo "releases\staging"
$zipPath = Join-Path $repo "releases\SkyForge-$Version.zip"

$exe = Join-Path $buildDir 'SkyForge.exe'
$pdb = Join-Path $buildDir 'SkyForge.pdb'
$guiBat = Join-Path $repo 'tools\SkyForge-GUI.bat'
$guiPs1 = Join-Path $repo 'tools\SkyForge-GUI.ps1'
$readme = Join-Path $repo 'README.md'
$license = Join-Path $repo 'LICENSE'

foreach ($required in $exe, $guiBat, $guiPs1, $readme, $license) {
    if (!(Test-Path -LiteralPath $required)) {
        throw "[SkyForge] Missing required release artifact: $required"
    }
}

if (Test-Path -LiteralPath $stageDir) {
    Remove-Item -LiteralPath $stageDir -Recurse -Force
}
if (Test-Path -LiteralPath $zipPath) {
    Remove-Item -LiteralPath $zipPath -Force
}

New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
Copy-Item -LiteralPath $exe -Destination (Join-Path $stageDir 'SkyForge.exe')
if (Test-Path -LiteralPath $pdb) {
    Copy-Item -LiteralPath $pdb -Destination (Join-Path $stageDir 'SkyForge.pdb')
}
Copy-Item -LiteralPath $guiBat -Destination (Join-Path $stageDir 'SkyForge-GUI.bat')
Copy-Item -LiteralPath $guiPs1 -Destination (Join-Path $stageDir 'SkyForge-GUI.ps1')
Copy-Item -LiteralPath $readme -Destination (Join-Path $stageDir 'README.md')
Copy-Item -LiteralPath $license -Destination (Join-Path $stageDir 'LICENSE')

Add-Type -AssemblyName System.IO.Compression.FileSystem
[System.IO.Compression.ZipFile]::CreateFromDirectory($stageDir, $zipPath)
Remove-Item -LiteralPath $stageDir -Recurse -Force

Write-Host "[SkyForge] Packaged standalone release archive: $zipPath"
$zip = [System.IO.Compression.ZipFile]::OpenRead($zipPath)
try {
    foreach ($entry in ($zip.Entries | Sort-Object FullName)) {
        Write-Host ("  {0,-24} {1,10:N0} bytes" -f $entry.FullName, $entry.Length)
    }
} finally {
    $zip.Dispose()
}
