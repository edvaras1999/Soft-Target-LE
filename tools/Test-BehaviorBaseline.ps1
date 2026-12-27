param(
    [Parameter(Mandatory=$true)][string]$StageRoot,
    [Parameter(Mandatory=$true)][string]$NemesisRoot,
    [Parameter(Mandatory=$true)][string]$OutputRoot
)
$ErrorActionPreference = 'Stop'
$stage = (Resolve-Path -LiteralPath $StageRoot).Path
$engine = Join-Path (Resolve-Path -LiteralPath $NemesisRoot).Path 'Nemesis_Engine'
$out = [IO.Path]::GetFullPath($OutputRoot)
if (Test-Path -LiteralPath $out) { throw 'A pasta de validação já existe.' }
New-Item -ItemType Directory -Path $out | Out-Null

function Normalize-Node([string]$Text, [bool]$IgnoreArraySizes) {
    $Text = [regex]::Replace($Text, '(?s)<!-- MOD_CODE .*? OPEN -->.*?(?=<!-- ORIGINAL -->|<!-- CLOSE -->)', '')
    $Text = [regex]::Replace($Text, '(?s)<!--.*?-->', '')
    $Text = [Net.WebUtility]::HtmlDecode($Text)
    $Text = [regex]::Replace($Text, '\s+', '')
    if ($IgnoreArraySizes) { $Text = [regex]::Replace($Text, 'numelements="[0-9]+"', 'numelements="N"') }
    return $Text
}

$results = @()
Push-Location -LiteralPath $engine
try {
    foreach ($group in '1hm_behavior','defaultmale','defaultfemale','horsebehavior') {
        $xmlPath = Join-Path $out "$group.xml"
        & '.\hkxcmd.exe' convert '-v:XML' '-i' ".\cached_behaviors\$group.hkx" '-o' $xmlPath
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $xmlPath)) {
            throw "Falha ao converter $group."
        }
        $xml = [xml](Get-Content -LiteralPath $xmlPath -Raw)
        $nodes = @{}
        foreach ($node in $xml.SelectNodes('//hkobject[@name]')) {
            $nodes[$node.GetAttribute('name')] = $node
        }
        $matched = 0
        $new = 0
        $different = @()
        $missing = @()
        $folder = Join-Path $stage "Nemesis_Engine/mod/dblu/$group"
        foreach ($file in Get-ChildItem -LiteralPath $folder -File -Filter '*.txt') {
            if ($file.BaseName -like '#dblu*') { $new++; continue }
            $node = $nodes[$file.BaseName]
            if (-not $node) { $missing += $file.BaseName; continue }
            $ignoreSizes = $group -in 'defaultmale','defaultfemale'
            $original = Normalize-Node (Get-Content -LiteralPath $file.FullName -Raw) $ignoreSizes
            $baseline = Normalize-Node $node.OuterXml $ignoreSizes
            if ($original -eq $baseline) { $matched++ } else { $different += $file.BaseName }
        }
        $results += [pscustomobject]@{
            Group = $group
            MatchedOriginal = $matched
            NewNodes = $new
            Different = $different
            Missing = $missing
        }
    }
} finally { Pop-Location }
$results | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $out 'baseline-report.json') -Encoding UTF8
$results | Select-Object Group,MatchedOriginal,NewNodes,@{n='Different';e={$_.Different.Count}},@{n='Missing';e={$_.Missing.Count}}
