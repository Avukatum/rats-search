# Windows PowerShell 5.1. Never removes source logs or database files.
[CmdletBinding()]
param(
    [string]$DataDirectory,
    [switch]$IncludeDetails
)
$ErrorActionPreference = 'Stop'
$helper = Join-Path $PSScriptRoot 'diagnostics\diagnostics-common.ps1'
if (-not (Test-Path -LiteralPath $helper)) { $helper = Join-Path $PSScriptRoot 'diagnostics-common.ps1' }
. $helper
$DataDirectory = Resolve-KRDataDirectory $DataDirectory
$statePath = Join-Path $DataDirectory 'krats-diagnostics-session.json'
$detailPath = Join-Path $DataDirectory 'krats-detailed-logging.flag'
if (-not (Test-Path -LiteralPath $statePath -PathType Leaf)) { throw 'No diagnostics session found.' }
$s = Get-Content -LiteralPath $statePath -Raw -Encoding UTF8 | ConvertFrom-Json
$folder = (Resolve-Path -LiteralPath $s.folder).Path
$from = [DateTimeOffset]::Parse($s.from, [Globalization.CultureInfo]::InvariantCulture)
$endFile = Join-Path $folder 'end.txt'
if (-not (Test-Path -LiteralPath $endFile)) { Write-KRNewFile $endFile ([DateTimeOffset]::Now.ToString('o')) }
$to = [DateTimeOffset]::Parse([IO.File]::ReadAllText($endFile), [Globalization.CultureInfo]::InvariantCulture)
if ($s.detailed -and (Test-Path -LiteralPath $detailPath) -and ([IO.File]::ReadAllText($detailPath) -eq $s.id)) {
    Remove-Item -LiteralPath $detailPath
}
$done = Join-Path $folder 'monitor.done'
for ($i=0; $i -lt 30 -and -not (Test-Path -LiteralPath $done); $i++) { Start-Sleep -Seconds 1 }
$monitorStatus = if (Test-Path -LiteralPath $done) { (Get-Content -LiteralPath $done -Raw).Trim() } else { 'notConfirmedStopped' }
if ($monitorStatus -ne 'ok') { Write-Warning "Monitor status: $monitorStatus" }
Save-KRSnapshot $DataDirectory $folder 'after'
if ($to -lt $from) { throw 'Session end precedes start.' }
# The application log has local wall time, not an offset. Refuse ambiguous
# offset changes; keep the local session and raw logs for manual investigation.
if ($to.Offset -ne $from.Offset) { throw 'UTC offset changed during session; manual log export required.' }
$fromText = $from.ToString('yyyy-MM-dd HH:mm:ss.fff', [Globalization.CultureInfo]::InvariantCulture)
$toText = $to.ToString('yyyy-MM-dd HH:mm:ss.fff', [Globalization.CultureInfo]::InvariantCulture)
$mode = if ($IncludeDetails) { 'detailed' } else { 'compact' }
$zip = Join-Path $folder ("diagnostics-$mode.zip")
if (Test-Path -LiteralPath $zip) {
    $zip = Join-Path $folder ("diagnostics-$mode-" + [guid]::NewGuid().ToString('N').Substring(0,8) + '.zip')
}
$stage = Join-Path $folder ('export-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
$pattern = 'Crawler (?:mode (?:begin|report|carry)|admission|queue load|slot load|retry|metadata aggregate|metadata limits|stats:|DHT:|discovery epoch)|DHT crawler (?:started|stopped)|Spider pool applied|DHT (?:traffic|get_peers|RPC|routing)|BEP51.*(?:stats|summary)|BT (?:state|connections|socket error|inbound stats|metadata totals|metadata milestone totals)|Public tracker stats|BEP33 (?:stats|totals)|Rats P2P overlay|Manticore (?:owned daemon verified|shutdown)|Executing verified stopwait|Log budget applied|Metadata detail logging|\[App\] Version|\[Application\] (?:starting|stopping)|\[WARN\s*\]|\[ERROR\s*\]'
$files = @(Get-ChildItem -LiteralPath $DataDirectory -File | Where-Object { $_.Name -match '^rats-search\.log(?:\.\d+)?$' } |
    Sort-Object @{Expression={ if ($_.Name -match '\.(\d+)$') { [int]$matches[1] } else { 0 } }; Descending=$true})
$manifestFiles = @()
$earliest = $null; $latest = $null; $total = 0
foreach ($file in $files) {
    $first = $null; $last = $null; $n = 0; $readError = $null
    $reader = $null; $writer = $null; $includePrevious = $false
    try {
        $share = [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
        $reader = [IO.StreamReader]::new([IO.FileStream]::new($file.FullName, [IO.FileMode]::Open, [IO.FileAccess]::Read, $share))
        while (($line = $reader.ReadLine()) -ne $null) {
            if ($line -notmatch '^\[(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3})\]') {
                if ($includePrevious -and $writer) { $writer.WriteLine($line); $n++; $total++ }
                continue
            }
            $includePrevious = $false
            $stamp = $matches[1]
            if (-not $first) { $first = $stamp }
            $last = $stamp
            if (-not $earliest -or [string]::CompareOrdinal($stamp,$earliest) -lt 0) { $earliest = $stamp }
            if (-not $latest -or [string]::CompareOrdinal($stamp,$latest) -gt 0) { $latest = $stamp }
            if ([string]::CompareOrdinal($stamp,$fromText) -lt 0 -or [string]::CompareOrdinal($stamp,$toText) -gt 0) { continue }
            if (-not $IncludeDetails -and $line -notmatch $pattern) { continue }
            if (-not $writer) { $writer = [IO.StreamWriter]::new((Join-Path $stage ($file.Name + '.txt')), $false, [Text.UTF8Encoding]::new($false)) }
            $writer.WriteLine($line); $n++; $total++; $includePrevious = $true
        }
    } catch { $readError = $_.ToString(); Write-Warning "Log read incomplete: $($file.Name)" }
    finally { if ($reader) { $reader.Dispose() }; if ($writer) { $writer.Dispose() } }
    $manifestFiles += [pscustomobject]@{ file=$file.Name; bytesAtEnumeration=$file.Length; firstTimestamp=$first; lastTimestamp=$last; exportedLines=$n; readError=$readError }
}
$appRunning = (@(Get-Process -Name KRSearch,RatsSearch -ErrorAction SilentlyContinue).Count -gt 0)
$possibleStartGap = (-not $earliest -or [string]::CompareOrdinal($earliest,$fromText) -gt 0)
$manifest = [ordered]@{ session=$s.id; from=$from.ToString('o'); to=$to.ToString('o'); mode=$mode; detailRequested=$s.detailed;
    monitorStatus=$monitorStatus; appRunningAtExport=$appRunning; possibleStartGap=$possibleStartGap; earliestAvailable=$earliest;
    latestAvailable=$latest; exportedLines=$total; files=$manifestFiles; intervalSeconds=$s.intervalSeconds;
    note='Log time is local. Retention/rotation, buffering, restart or live export may leave gaps. No guarantee of completeness or anonymization.' }
$manifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $stage 'manifest.json') -Encoding UTF8
foreach ($name in @('start.txt','end.txt','process.csv','network.csv','settings-before.json','settings-after.json','db-before.csv','db-after.csv','monitor.started','monitor-error.txt')) {
    $source = Join-Path $folder $name
    if (Test-Path -LiteralPath $source -PathType Leaf) { Copy-Item -LiteralPath $source -Destination $stage }
}
Compress-Archive -LiteralPath @(Get-ChildItem -LiteralPath $stage -File | ForEach-Object { $_.FullName }) -DestinationPath $zip -CompressionLevel Optimal
# Only the generated staging copy is removed. Preserve every source file.
Remove-Item -LiteralPath $stage -Recurse
if ($monitorStatus -in @('ok','error')) { Remove-Item -LiteralPath $statePath }
else { Write-Warning 'Session state retained for retry until monitor termination is confirmed.' }
if ($possibleStartGap -or $appRunning -or $total -eq 0) { Write-Warning 'Export may be incomplete; see manifest.json. Prefer normal application shutdown before export.' }
Write-Host "Created: $zip"
Write-Host 'Review before sharing: selected log lines can still contain private identifiers.'
