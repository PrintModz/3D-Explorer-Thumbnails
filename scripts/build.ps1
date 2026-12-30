<#
.SYNOPSIS
  Baut die Projektmappe mit MSBuild (Visual Studio 2022 oder neuer bzw. Build Tools).
.EXAMPLE
  .\scripts\build.ps1 -Configuration Release
#>
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string]$Project = '3D-Explorer-Thumbnails.sln',
    [switch]$Rebuild
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'Visual Studio oder die Build Tools wurden nicht gefunden (siehe docs\BUILD.md).' }
$msbuild = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw 'MSBuild mit C++-Werkzeugen wurde nicht gefunden (siehe docs\BUILD.md).' }
$target = if ($Rebuild) { 'Rebuild' } else { 'Build' }
& $msbuild (Join-Path $root $Project) "/t:$target" "/p:Configuration=$Configuration" '/p:Platform=x64' /m /nologo /v:minimal
if ($LASTEXITCODE -ne 0) { throw "Build fehlgeschlagen (Exitcode $LASTEXITCODE)." }
