param(
    [Parameter(Mandatory=$true)][string]$McoRoot,
    [Parameter(Mandatory=$true)][string]$NemesisRoot,
    [Parameter(Mandatory=$true)][string]$HorsePatchArchive,
    [Parameter(Mandatory=$true)][string]$OutputRoot
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$mco = (Resolve-Path -LiteralPath $McoRoot).Path
$nemesis = (Resolve-Path -LiteralPath $NemesisRoot).Path
$patch = (Resolve-Path -LiteralPath $HorsePatchArchive).Path
$output = [IO.Path]::GetFullPath($OutputRoot)
if (Test-Path -LiteralPath $output) { throw 'A pasta de saída já existe. Escolhe uma pasta nova.' }
$amco = Join-Path $mco 'Nemesis_Engine/mod/amco'
$horse = Join-Path $nemesis 'Nemesis_Engine/cached_behaviors/horsebehavior.hkx'
if (-not (Test-Path -LiteralPath $amco -PathType Container)) { throw 'Patch amco ausente.' }
if (-not (Test-Path -LiteralPath $horse -PathType Leaf)) { throw 'horsebehavior LE ausente no cache.' }

function Assert-Havok32([string]$File) {
    $stream = [IO.File]::OpenRead($File)
    try {
        $header = New-Object byte[] 20
        if ($stream.Read($header, 0, 20) -ne 20 -or
            $header[0] -ne 0x57 -or $header[1] -ne 0xE0 -or
            $header[2] -ne 0xE0 -or $header[3] -ne 0x57 -or $header[16] -ne 4) {
            throw "HKX fora do formato Havok 32 bits esperado: $File"
        }
    } finally { $stream.Dispose() }
}
Assert-Havok32 $horse
$clips = @(Get-ChildItem -LiteralPath (Join-Path $mco 'meshes') -Recurse -File -Filter '*.hkx')
if ($clips.Count -eq 0) { throw 'Não foram encontrados HKX do MCO.' }
foreach ($clip in $clips) { Assert-Havok32 $clip.FullName }

$archive = [IO.Compression.ZipFile]::OpenRead($patch)
try {
    $horseNodes = @($archive.Entries | Where-Object {
        $_.FullName -match '^Nemesis_Engine/mod/tdmh/horsebehavior/#[0-9]+\.txt$'
    })
    if ($horseNodes.Count -eq 0) { throw 'Patch tdmh sem nós de cavalo.' }
    $target = Join-Path $output 'Nemesis_Engine/mod/dblu'
    New-Item -ItemType Directory -Path $target -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $mco 'meshes') -Destination $output -Recurse
    Copy-Item -LiteralPath (Join-Path $mco 'Attack_DXP.esp') -Destination $output
    $encoding = [Text.UTF8Encoding]::new($false)
    $mcoNodes = @(Get-ChildItem -LiteralPath $amco -Recurse -File -Filter '*.txt')
    foreach ($node in $mcoNodes) {
        $relative = $node.FullName.Substring($amco.Length + 1).Replace('amco$', 'dblu$')
        $destination = Join-Path $target $relative
        New-Item -ItemType Directory -Force (Split-Path $destination) | Out-Null
        $text = [IO.File]::ReadAllText($node.FullName).Replace('~amco~', '~dblu~').Replace('amco$', 'dblu$')
        [IO.File]::WriteAllText($destination, $text, $encoding)
    }
    foreach ($node in $horseNodes) {
        $destination = Join-Path $target ('horsebehavior/' + [IO.Path]::GetFileName($node.FullName))
        if (Test-Path -LiteralPath $destination) { throw "Colisão de nó: $destination" }
        New-Item -ItemType Directory -Force (Split-Path $destination) | Out-Null
        $reader = [IO.StreamReader]::new($node.Open())
        try { $text = $reader.ReadToEnd().Replace('~tdmh~', '~dblu~').Replace('tdmh$', 'dblu$') }
        finally { $reader.Dispose() }
        [IO.File]::WriteAllText($destination, $text, $encoding)
    }
    [IO.File]::WriteAllText((Join-Path $target 'info.ini'),
        "name=Dragonborn Unleashed - MCO and horse patch`r`nauthor=Distar and TDM patch authors`r`nsite=www.skyrim-guild.com`r`nauto=null`r`n", $encoding)
    $report = [ordered]@{
        McoHavok32Files = $clips.Count
        McoPatchNodes = $mcoNodes.Count
        HorsePatchNodes = $horseNodes.Count
        HorseCacheSHA256 = (Get-FileHash -LiteralPath $horse -Algorithm SHA256).Hash
        Status = 'Staged only. Run Nemesis and validate horse node compatibility before use.'
    }
    $report | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'behavior-stage-report.json') -Encoding UTF8
    $report
} finally { $archive.Dispose() }
