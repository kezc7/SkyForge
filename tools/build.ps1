# SPDX-License-Identifier: GPL-3.0-or-later
param(
    [ValidateSet('Release', 'Debug')][string]$Config = 'Release',
    [switch]$Clean
)
$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$buildDir = Join-Path $repo "build\$Config"

$vs18Tools = "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
$vs18 = "C:\Program Files\Microsoft Visual Studio\18\Community"
$cmake = "$vs18\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$ctest = "$vs18\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe"
$ninja = "$vs18\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
$vsDevCmd = "$vs18Tools\Common7\Tools\VsDevCmd.bat"
$prefixPath = "k:\Development\DovahPad\build\release\vcpkg_installed\x64-windows-static-md"

foreach ($tool in $cmake, $ctest, $ninja, $vsDevCmd, $prefixPath) {
    if (!(Test-Path -LiteralPath $tool)) {
        throw "[SkyForge] Required path not found: $tool"
    }
}

if ($Clean -and (Test-Path -LiteralPath $buildDir)) {
    Remove-Item -LiteralPath $buildDir -Recurse -Force
}

$envLines = cmd /c "`"$vsDevCmd`" -arch=x64 -host_arch=x64 -no_logo 2>nul && set"
foreach ($line in $envLines) {
    if ($line -match '^([^=]+)=(.*)$') {
        [System.Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
    }
}
Write-Host "[SkyForge] Compiler: MSVC $env:VCToolsVersion"

& $cmake -S $repo -B $buildDir -G Ninja `
    "-DCMAKE_MAKE_PROGRAM=$ninja" `
    "-DCMAKE_PREFIX_PATH=$prefixPath" `
    "-DCMAKE_BUILD_TYPE=$Config" `
    "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded" `
    -DBUILD_TESTING=ON
if ($LASTEXITCODE -ne 0) {
    throw "[SkyForge] Configure failed (exit $LASTEXITCODE)"
}

& $cmake --build $buildDir --parallel
if ($LASTEXITCODE -ne 0) {
    throw "[SkyForge] Build failed (exit $LASTEXITCODE)"
}

& $ctest --test-dir $buildDir --output-on-failure
if ($LASTEXITCODE -ne 0) {
    throw "[SkyForge] Tests failed (exit $LASTEXITCODE)"
}

Write-Host "[SkyForge] Done: $buildDir\SkyForge.exe"
