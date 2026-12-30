<#
.SYNOPSIS
  Erzeugt die Testdateien in tests\fixtures. Alle Modelle sind rechnerisch erzeugt (gemeinfrei).
#>
param([string]$Out = (Join-Path $PSScriptRoot 'fixtures'))
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression
$inv = [Globalization.CultureInfo]::InvariantCulture

function Get-Torus([double]$R, [double]$r2, [int]$n, [int]$m) {
    $v = New-Object Collections.Generic.List[string]; $t = New-Object Collections.Generic.List[string]
    for ($i = 0; $i -lt $n; $i++) { for ($j = 0; $j -lt $m; $j++) {
        $a = 2 * [math]::PI * $i / $n; $b = 2 * [math]::PI * $j / $m; $d = $R + $r2 * [math]::Cos($b)
        $v.Add([string]::Format($inv, '<vertex x="{0:0.####}" y="{1:0.####}" z="{2:0.####}"/>', $d * [math]::Cos($a), $d * [math]::Sin($a), $r2 * [math]::Sin($b) + $r2))
        $i2 = ($i + 1) % $n; $j2 = ($j + 1) % $m
        $p = $i * $m + $j; $q = $i2 * $m + $j; $s = $i2 * $m + $j2; $u = $i * $m + $j2
        $t.Add("<triangle v1=`"$p`" v2=`"$q`" v3=`"$s`"/><triangle v1=`"$p`" v2=`"$s`" v3=`"$u`"/>")
    } }
    "<mesh><vertices>$($v -join '')</vertices><triangles>$($t -join '')</triangles></mesh>"
}
$cube = '<mesh><vertices><vertex x="0" y="0" z="0"/><vertex x="10" y="0" z="0"/><vertex x="10" y="10" z="0"/><vertex x="0" y="10" z="0"/><vertex x="0" y="0" z="10"/><vertex x="10" y="0" z="10"/><vertex x="10" y="10" z="10"/><vertex x="0" y="10" z="10"/></vertices><triangles><triangle v1="0" v2="2" v3="1"/><triangle v1="0" v2="3" v3="2"/><triangle v1="4" v2="5" v3="6"/><triangle v1="4" v2="6" v3="7"/><triangle v1="0" v2="1" v3="5"/><triangle v1="0" v2="5" v3="4"/><triangle v1="1" v2="2" v3="6"/><triangle v1="1" v2="6" v3="5"/><triangle v1="2" v2="3" v3="7"/><triangle v1="2" v2="7" v3="6"/><triangle v1="3" v2="0" v3="4"/><triangle v1="3" v2="4" v3="7"/></triangles></mesh>'

function Write-Zip([string]$name, $parts) {
    $path = Join-Path $Out $name
    if (Test-Path $path) { Remove-Item $path }
    $fs = [IO.File]::Create($path)
    $zip = New-Object IO.Compression.ZipArchive($fs, [IO.Compression.ZipArchiveMode]::Create)
    foreach ($k in $parts.Keys) {
        $e = $zip.CreateEntry($k, [IO.Compression.CompressionLevel]::Optimal)
        $e.LastWriteTime = [DateTimeOffset]::new(2026, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
        $w = New-Object IO.StreamWriter($e.Open(), (New-Object Text.UTF8Encoding($false)))
        $w.Write($parts[$k]); $w.Close()
    }
    $zip.Dispose(); $fs.Close()
}
$types = '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>'
$rels = '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>'
$ns = 'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02"'

# Zwei farbige Objekte, Komponenten und Transformationen
$model = "<?xml version=`"1.0`" encoding=`"UTF-8`"?><model unit=`"millimeter`" $ns><resources><basematerials id=`"1`"><base name=`"Blau`" displaycolor=`"#2F7FD0`"/><base name=`"Gelb`" displaycolor=`"#F2C230FF`"/></basematerials><object id=`"2`" type=`"model`" pid=`"1`" pindex=`"0`">$(Get-Torus 20 6 72 28)</object><object id=`"3`" type=`"model`" pid=`"1`" pindex=`"1`">$cube</object><object id=`"4`" type=`"model`"><components><component objectid=`"2`"/><component objectid=`"3`" transform=`"1.2 0 0 0 1.2 0 0 0 2 -6 -6 0`"/></components></object></resources><build><item objectid=`"4`" transform=`"1 0 0 0 1 0 0 0 1 100 100 0`"/></build></model>"
Write-Zip 'zwei-objekte.3mf' ([ordered]@{'[Content_Types].xml' = $types; '_rels/.rels' = $rels; '3D/3dmodel.model' = $model })

# Aufbau wie bei Bambu Studio: Geometrie in eigenem Teil, Filamentfarben in Metadaten
$ns2 = "$ns xmlns:p=`"http://schemas.microsoft.com/3dmanufacturing/production/2015/06`""
$sub = "<?xml version=`"1.0`" encoding=`"UTF-8`"?><model unit=`"millimeter`" $ns2><resources><object id=`"1`" type=`"model`">$cube</object><object id=`"2`" type=`"model`">$(Get-Torus 9 2.5 48 20)</object><object id=`"3`" type=`"model`">$cube</object></resources></model>"
$main = "<?xml version=`"1.0`" encoding=`"UTF-8`"?><model unit=`"millimeter`" $ns2 requiredextensions=`"p`"><resources><object id=`"8`" type=`"model`"><components><component p:path=`"/3D/Objects/object_1.model`" objectid=`"1`"/><component p:path=`"/3D/Objects/object_1.model`" objectid=`"2`" transform=`"1 0 0 0 1 0 0 0 1 5 5 10`"/><component p:path=`"/3D/Objects/object_1.model`" objectid=`"3`" transform=`"9 0 0 0 9 0 0 0 9 0 0 0`"/></components></object></resources><build><item objectid=`"8`" printable=`"1`"/></build></model>"
$cfg = '<?xml version="1.0" encoding="UTF-8"?><config><object id="8"><metadata key="extruder" value="2"/><part id="1" subtype="normal_part"><metadata key="extruder" value="1"/></part><part id="2" subtype="normal_part"><metadata key="name" value="Ring"/></part><part id="3" subtype="modifier_part"/></object></config>'
$project = "{`n  `"filament_colour`": [`n    `"#20A060`",`n    `"#E04050`"`n  ],`n  `"version`": `"1`"`n}"
Write-Zip 'produktionserweiterung.3mf' ([ordered]@{'[Content_Types].xml' = $types; '_rels/.rels' = $rels; '3D/3dmodel.model' = $main; '3D/Objects/object_1.model' = $sub; 'Metadata/model_settings.config' = $cfg; 'Metadata/project_settings.config' = $project })
