<#
.SYNOPSIS
  Erzeugt src\settings\app.ico aus dem eingebauten Beispielmodell. Keine fremden Grafiken.
#>
param([string]$Tool = (Join-Path (Split-Path $PSScriptRoot -Parent) 'out\Release\ThumbTool.exe'),
      [string]$Out = (Join-Path (Split-Path $PSScriptRoot -Parent) 'src\settings\app.ico'))
$ErrorActionPreference = 'Stop'
$sizes = 16, 24, 32, 48, 64, 128, 256
$images = foreach ($s in $sizes) {
    $png = Join-Path $env:TEMP "e3dt-icon-$s.png"
    & $Tool sample $png $s | Out-Null
    , [IO.File]::ReadAllBytes($png)
    Remove-Item $png
}
$w = New-Object IO.BinaryWriter([IO.File]::Create($Out))
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $b = [byte]($sizes[$i] % 256)
    $w.Write($b); $w.Write($b); $w.Write([byte]0); $w.Write([byte]0)
    $w.Write([uint16]1); $w.Write([uint16]32)
    $w.Write([uint32]$images[$i].Length); $w.Write([uint32]$offset)
    $offset += $images[$i].Length
}
foreach ($img in $images) { $w.Write($img) }
$w.Close()
