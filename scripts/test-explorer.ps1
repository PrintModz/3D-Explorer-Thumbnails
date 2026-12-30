<#
.SYNOPSIS
  Prüft die echte Windows-Integration: fordert Thumbnails über den Shell-Thumbnail-Cache an,
  also über denselben Weg wie der Explorer (inklusive isoliertem Prozess dllhost.exe).
.EXAMPLE
  .\scripts\test-explorer.ps1 -Path C:\Modelle
#>
param([Parameter(Mandatory)][string]$Path, [string]$Out = (Join-Path $env:TEMP 'e3dt-shelltest'),
      [int[]]$Sizes = (96, 256), [string]$Tool = (Join-Path (Split-Path $PSScriptRoot -Parent) 'out\Release\ThumbTool.exe'))
[Console]::OutputEncoding = [Text.Encoding]::UTF8
New-Item -ItemType Directory -Force $Out | Out-Null
foreach ($e in '.stl', '.3mf') {
    $h = Get-ItemProperty "Registry::HKEY_CLASSES_ROOT\$e\ShellEx\{E357FCCD-A995-4576-B01F-234630154E96}" -ErrorAction SilentlyContinue
    "$e  Handler: $($h.'(default)')"
}
$bad = 0
foreach ($f in Get-ChildItem $Path -File | Where-Object Extension -in '.stl', '.3mf') {
    foreach ($s in $Sizes) {
        $r = (& $Tool shell $f.FullName (Join-Path $Out "$($f.Name)-$s.png") $s) -join ' '
        if ($LASTEXITCODE) { $bad++ }
        '{0,-32} {1,5} px  {2}' -f $f.Name, $s, $r
    }
}
"Fehlgeschlagen: $bad"
if ($bad) { exit 1 }
