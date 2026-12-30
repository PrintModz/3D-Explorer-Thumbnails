<#
.SYNOPSIS
  Erstellt Installer, portables ZIP und Prüfsummen in out\dist (Release-Build vorausgesetzt).
#>
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$bin = Join-Path $root 'out\Release'
$dist = Join-Path $root 'out\dist'
$version = [regex]::Match((Get-Content (Join-Path $root 'src\platform\version.h') -Raw), 'E3DT_VERSION_STRING "([^"]+)"').Groups[1].Value
foreach ($f in 'ExplorerThumbnails3D.dll', '3DExplorerThumbnails.exe') {
    if (-not (Test-Path (Join-Path $bin $f))) { throw "$f fehlt, bitte zuerst scripts\build.ps1 ausführen." }
}
$iscc = @((Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source,
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 wurde nicht gefunden (https://jrsoftware.org/isinfo.php).' }

New-Item -ItemType Directory -Force $dist | Out-Null
Get-ChildItem $dist -File | Remove-Item
& $iscc /Qp "/DAppVersion=$version" "/DBinDir=$bin" "/DOutputDir=$dist" (Join-Path $root 'installer\setup.iss')
if ($LASTEXITCODE -ne 0) { throw "Inno Setup meldet Fehler $LASTEXITCODE." }

$stage = Join-Path $root 'out\portable\3D-Explorer-Thumbnails'
if (Test-Path $stage) { Remove-Item $stage -Recurse }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item (Join-Path $bin 'ExplorerThumbnails3D.dll'), (Join-Path $bin '3DExplorerThumbnails.exe') $stage
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $stage 'LICENSE.txt')
Copy-Item (Join-Path $root 'installer\PORTABLE.txt') (Join-Path $stage 'LIESMICH.txt')
Compress-Archive -Path $stage -DestinationPath (Join-Path $dist "3D-Explorer-Thumbnails-$version-Portable-x64.zip") -Force

$sums = Get-ChildItem $dist -File | Where-Object Name -ne 'SHA256SUMS.txt' | ForEach-Object {
    "$((Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLower())  $($_.Name)" }
[IO.File]::WriteAllLines((Join-Path $dist 'SHA256SUMS.txt'), [string[]]$sums)
Get-ChildItem $dist | Select-Object Name, Length | Format-Table -AutoSize
