# Windows PowerShell 5.1. Copies selected lines; never removes source logs.
[CmdletBinding()]
param(
    [string]$LogDirectory = (Join-Path $env:APPDATA 'Rats Search'),
    [Parameter(Mandatory=$true)][string]$DestinationZip,
    [Parameter(Mandatory=$true)][datetime]$From,
    [Parameter(Mandatory=$true)][datetime]$To,
    [switch]$IncludeMetadata,
    [string]$ProcessCsv
)
$ErrorActionPreference = 'Stop'
if ($To -le $From) { throw 'Invalid time interval.' }
if (Test-Path -LiteralPath $DestinationZip) { throw 'Destination already exists.' }
if ([IO.Path]::GetExtension($DestinationZip) -ne '.zip') { throw 'Destination must end in .zip.' }
$files = @(Get-ChildItem -LiteralPath $LogDirectory -File | Where-Object { $_.Name -match '^rats-search\.log(?:\.\d+)?$' } | Sort-Object LastWriteTime,Name)
if (!$files) { throw 'No Rats Search logs found.' }
$pattern = 'Crawler (?:mode|admission|queue|slot|retry|metadata limits)|DHT crawler started|Spider pool applied|DHT (?:traffic|get_peers|RPC|routing)|BEP51.*(?:stats|summary)|BT (?:state|connections|socket error|inbound stats)|Public tracker stats|Rats P2P overlay|Manticore owned daemon verified|Manticore shutdown|Executing verified stopwait|Indexing (?:result|stats)'
if ($IncludeMetadata) { $pattern += '|BEP33:|Metadata milestones|Crawler metadata result|Failed to get metadata for|Indexed torrent|Indexing torrent' }
$fromText=$From.ToString('yyyy-MM-dd HH:mm:ss.fff',[Globalization.CultureInfo]::InvariantCulture)
$toText=$To.ToString('yyyy-MM-dd HH:mm:ss.fff',[Globalization.CultureInfo]::InvariantCulture)
$temp=Join-Path ([IO.Path]::GetTempPath()) ('krats-diag-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temp | Out-Null
try {
    $total=0
    foreach ($file in $files) {
        $dst=Join-Path $temp ($file.Name+'.txt')
        $reader=[IO.StreamReader]::new([IO.FileStream]::new($file.FullName,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite))
        $writer=$null
        try {
            while (($line=$reader.ReadLine()) -ne $null) {
                if ($line.Length -lt 25 -or $line[0] -ne '[') { continue }
                $stamp=$line.Substring(1,23)
                if ([string]::CompareOrdinal($stamp,$fromText) -lt 0 -or [string]::CompareOrdinal($stamp,$toText) -gt 0) { continue }
                if ($line -notmatch $pattern) { continue }
                if (!$writer) { $writer=[IO.StreamWriter]::new($dst,$false,[Text.UTF8Encoding]::new($false)) }
                $writer.WriteLine($line); $total++
            }
        } finally { $reader.Dispose(); if ($writer) { $writer.Dispose() } }
    }
    if (!$total) { throw 'No matching lines in the selected time interval.' }
    if ($ProcessCsv) { Copy-Item -LiteralPath $ProcessCsv -Destination (Join-Path $temp 'process.csv') }
    Compress-Archive -Path (Join-Path $temp '*') -DestinationPath $DestinationZip -CompressionLevel Optimal
    Write-Output ("Exported "+$total+" lines. Review archive before sharing; logs may contain identifiers.")
} finally { Remove-Item -LiteralPath $temp -Recurse -Force }
