<#
.SYNOPSIS
  Führt die automatisierten Tests in unabhängigen Gruppen parallel aus.
#>
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release')
$exe = Join-Path (Split-Path $PSScriptRoot -Parent) "out\$Configuration\Tests.exe"
if (-not (Test-Path $exe)) { throw "Tests.exe fehlt, bitte zuerst scripts\build.ps1 -Configuration $Configuration ausführen." }
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$watch = [Diagnostics.Stopwatch]::StartNew()
$groups = 'stl:', '3mf:', 'budget:', 'fuzz: STL', 'fuzz: 3MF', 'fuzz: XML', 'render:', 'groß:', 'shell:'
$jobs = foreach ($g in $groups) {
    $psi = New-Object Diagnostics.ProcessStartInfo $exe, "`"$g`""
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.StandardOutputEncoding = [Text.Encoding]::UTF8
    $p = [Diagnostics.Process]::Start($psi)
    [pscustomobject]@{ Process = $p; Output = $p.StandardOutput.ReadToEndAsync(); Group = $g }
}
$bad = 0; $ok = 0
foreach ($j in $jobs) {
    $j.Process.WaitForExit()
    $text = $j.Output.Result
    ($text -split "`r?`n") | Where-Object { $_ -match '^\[|^        ' } | Write-Output
    if ($text -match '(\d+) bestanden, (\d+) fehlgeschlagen') { $ok += [int]$Matches[1]; $bad += [int]$Matches[2] }
    if ($j.Process.ExitCode -ne 0 -and $text -notmatch '[1-9]\d* fehlgeschlagen') {
        $bad++; "[FEHL]  Gruppe '$($j.Group)' abgebrochen (Exitcode $($j.Process.ExitCode))"
    }
}
"`nGesamt: $ok bestanden, $bad fehlgeschlagen ({0:0.0} s)" -f $watch.Elapsed.TotalSeconds
if ($bad) { exit 1 }
