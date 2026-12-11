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
if ($s.id -notmatch '^[0-9a-f]{32}$' -or -not [IO.Path]::IsPathRooted($s.folder) -or
    -not ([IO.Path]::GetFileName($s.folder).EndsWith('-' + $s.id.Substring(0,8)))) { throw 'Invalid session state; refusing to act.' }
if ($s.dataDirectory -and $s.dataDirectory -ne $DataDirectory) { throw 'Session data directory mismatch.' }
$folder = [IO.Path]::GetFullPath($s.folder)
Assert-KRPlainPath $folder
$recovered = -not (Test-Path -LiteralPath $folder -PathType Container)
if ($recovered) { [IO.Directory]::CreateDirectory($folder) | Out-Null; Write-Warning "Recovered missing session folder: $folder" }
$from = [DateTimeOffset]::Parse($s.from, [Globalization.CultureInfo]::InvariantCulture)
$ownerMarker = Join-Path $folder 'session.owner'
if ($recovered) { Write-KRNewFile $ownerMarker $s.id }
$ownedFolder = $false
if (Test-Path -LiteralPath $ownerMarker -PathType Leaf) {
    Assert-KRPlainPath $ownerMarker
    $ownedFolder = [IO.File]::ReadAllText($ownerMarker) -eq $s.id
}
if (-not $ownedFolder) { Write-Warning 'Folder ownership not confirmed (legacy or incomplete session); source diagnostic files will be retained.' }
$stopOutcomes = [ordered]@{ app='notRunning'; daemon='notRunning'; monitor='notRunning'; recoveredFolder=$recovered; launchError=$s.launchError }
# Recover the app identity if the final state write failed after launch.
$appId = $s.app
$appMarker = Join-Path $folder 'app.identity.json'
if (-not $appId -and (Test-Path -LiteralPath $appMarker)) { $appId = Get-Content -LiteralPath $appMarker -Raw -Encoding UTF8 | ConvertFrom-Json }
$app = Get-KROwnedProcess $appId
if ($app) {
    try {
        if (-not $app.CloseMainWindow() -or -not $app.WaitForExit(30000)) { throw "GUI PID $($app.Id) did not close normally. Close/exit it manually and retry Stop." }
        $stopOutcomes.app = 'graceful'
    } finally { $app.Dispose() }
}
$otherApps = @(Get-Process -Name KRSearch,RatsSearch -ErrorAction SilentlyContinue)
if ($otherApps.Count) { throw "Unverified application PID $($otherApps.Id -join ', '); close normally before retrying. No process killed." }
$daemonMarker = Join-Path $folder 'daemon.identity.json'
$daemonId = $null
if (Test-Path -LiteralPath $daemonMarker -PathType Leaf) {
    Assert-KRPlainPath $daemonMarker
    $daemonId = Get-Content -LiteralPath $daemonMarker -Raw -Encoding UTF8 | ConvertFrom-Json
}
$daemons = @(Get-Process -Name krsearchd,searchd -ErrorAction SilentlyContinue)
if ($daemons.Count) {
    # Never use a PID file alone. Require a live observation made during this
    # session while the registered GUI was alive, matching executable and config.
    if ($daemons.Count -ne 1 -or -not $daemonId -or $daemons[0].Id -ne $daemonId.pid -or
        -not $s.daemonExe -or $daemonId.exe -ne $s.daemonExe -or -not $appId -or
        [long]$daemonId.startTicks -lt [long]$appId.startTicks) { throw "Unverified daemon PID $($daemons.Id -join ', '); refusing stopwait. State retained." }
    $d = Get-KROwnedProcess $daemonId
    if (-not $d) { throw 'Daemon identity changed; retry Stop.' }
    try {
        $pidFile = Join-Path $DataDirectory 'searchd.pid'
        $config = Join-Path $DataDirectory 'sphinx.conf'
        $info = Get-CimInstance Win32_Process -Filter "ProcessId=$($d.Id)" -ErrorAction Stop
        if (-not (Test-Path -LiteralPath $pidFile -PathType Leaf) -or
            ([IO.File]::ReadAllText($pidFile)).Trim() -ne [string]$d.Id -or
            -not (Test-Path -LiteralPath $config -PathType Leaf) -or
            -not (Test-KRDaemonConfig $info.CommandLine $DataDirectory)) { throw 'Daemon config/PID mismatch; no stopwait issued.' }
        Assert-KRPlainPath $pidFile
        $expectedPidPath = (Join-Path $DataDirectory 'searchd.pid').Replace('\','/')
        $configText = ([IO.File]::ReadAllText($config)).Replace('\','/')
        if ($configText -notmatch ('(?im)^\s*pid_file\s*=\s*' + [regex]::Escape($expectedPidPath) + '\s*
        Assert-KRPlainPath $config
        if (@(Get-Process -Name KRSearch,RatsSearch -ErrorAction SilentlyContinue).Count) { throw 'New GUI owner appeared; refusing stopwait.' }
        $check = Get-KROwnedProcess $daemonId
        if (-not $check) { throw 'Daemon identity changed immediately before stopwait.' }
        $check.Dispose()
        $stopProcess = Start-Process -FilePath $d.Path -ArgumentList ('--config "' + $config + '" --stopwait') -WindowStyle Hidden -PassThru
        try {
            if (-not $stopProcess.WaitForExit(30000) -or -not $d.WaitForExit(15000)) { throw "Daemon PID $($d.Id) did not stop; state retained. No force kill." }
            $stopOutcomes.daemon = "stopwait exit=$($stopProcess.ExitCode)"
        } finally { $stopProcess.Dispose() }
    } finally { $d.Dispose() }
}
if (@(Get-Process -Name KRSearch,RatsSearch,krsearchd,searchd -ErrorAction SilentlyContinue).Count) { throw 'A GUI/daemon is still running; no export/cleanup performed.' }
$endFile = Join-Path $folder 'end.txt'
if (-not (Test-Path -LiteralPath $endFile)) { Write-KRNewFile $endFile ([DateTimeOffset]::Now.ToString('o')) }
$to = [DateTimeOffset]::Parse([IO.File]::ReadAllText($endFile), [Globalization.CultureInfo]::InvariantCulture)
$done = Join-Path $folder 'monitor.done'
$monitor = Get-KROwnedProcess $s.monitor
if ($monitor) {
    try {
        if (-not $monitor.WaitForExit(30000)) {
            # Only the exact registered monitoring process is safe to force-stop.
            $check = Get-KROwnedProcess $s.monitor
            if (-not $check) { throw 'Monitor identity changed; retry Stop.' }
            try { $check.Kill(); if (-not $check.WaitForExit(10000)) { throw 'Monitor exit not confirmed.' } } finally { $check.Dispose() }
            $stopOutcomes.monitor = 'forced'
        } else { $stopOutcomes.monitor = 'graceful' }
    } finally { $monitor.Dispose() }
}
# Legacy state or a partially written state: refuse an unidentified matching worker.
$unverifiedWorkers = @(Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" -ErrorAction Stop |
    Where-Object { $_.ProcessId -ne $PID -and $_.CommandLine -and $_.CommandLine.IndexOf($folder,[StringComparison]::OrdinalIgnoreCase) -ge 0 -and $_.CommandLine -match 'monitor-diagnostics\.ps1' })
if ($unverifiedWorkers.Count) { throw "Unverified monitor PID $($unverifiedWorkers.ProcessId -join ', '); state retained." }
$monitorStatus = if ($stopOutcomes.monitor -eq 'forced') { 'forced' } elseif (Test-Path -LiteralPath $done) { (Get-Content -LiteralPath $done -Raw).Trim() } else { 'exitedWithoutMarker' }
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
$pattern = 'Crawler (?:mode (?:begin|report|carry)|admission|queue load|slot load|retry|metadata aggregate|metadata limits|stats:|DHT:|discovery epoch)|DHT crawler (?:started|stopped)|Spider pool applied|DHT (?:traffic|get_peers|RPC|routing)|BEP51.*(?:stats|summary)|BT (?:state|connections|socket error|inbound stats|metadata totals|metadata milestone totals)|Public tracker stats|Swarm queue totals|Swarm persistence totals|BEP33 (?:stats|totals)|Rats P2P overlay|Manticore (?:owned daemon verified|shutdown)|Executing verified stopwait|Log budget applied|Metadata detail logging|\[App\] Version|\[Application\] (?:starting|stopping)|\[WARN\s*\]|\[ERROR\s*\]'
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
    monitorStatus=$monitorStatus; stopOutcomes=$stopOutcomes; appRunningAtExport=$appRunning; possibleStartGap=$possibleStartGap; earliestAvailable=$earliest;
    latestAvailable=$latest; exportedLines=$total; files=$manifestFiles; intervalSeconds=$s.intervalSeconds;
    note='Log time is local. Retention/rotation, buffering, restart or live export may leave gaps. No guarantee of completeness or anonymization.' }
$sessionNames = @('start.txt','end.txt','process.csv','network.csv','settings-before.json','settings-after.json','db-before.csv','db-after.csv','monitor.started','monitor.done','monitor-error.txt','launch-error.txt','app.identity.json','daemon.identity.json','session.owner')
$manifest.sessionFolderOwned = $ownedFolder
$manifest.missingSessionFiles = @($sessionNames | Where-Object { -not (Test-Path -LiteralPath (Join-Path $folder $_) -PathType Leaf) })
$manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $stage 'manifest.json') -Encoding UTF8
$sourceCopies = @{}
foreach ($name in $sessionNames) {
    $source = Join-Path $folder $name
    if (Test-Path -LiteralPath $source -PathType Leaf) {
        Assert-KRPlainPath $source
        Copy-Item -LiteralPath $source -Destination $stage
        $sourceCopies[$name] = $source
    }
}
$stageFiles = @(Get-ChildItem -LiteralPath $stage -File)
Compress-Archive -LiteralPath @($stageFiles | ForEach-Object { $_.FullName }) -DestinationPath $zip -CompressionLevel Optimal
# Confirm every archive entry before deleting anything. Keep ZIP and inputs on error.
$verified = Confirm-KRArchive $zip $stageFiles
foreach ($file in $stageFiles) { Remove-KRVerifiedCopy $file.FullName $verified[$file.Name] }
if (-not @(Get-ChildItem -LiteralPath $stage -Force).Count) { Remove-Item -LiteralPath $stage }
if ($ownedFolder) {
    foreach ($name in $sourceCopies.Keys) { Remove-KRVerifiedCopy $sourceCopies[$name] $verified[$name] }
}
# Remove only this session's own control files after process exit and verified ZIP.
if (Test-Path -LiteralPath $detailPath) {
    if ([IO.File]::ReadAllText($detailPath) -ne $s.id) { throw 'Detail flag belongs to another session; retained.' }
    Remove-Item -LiteralPath $detailPath
}
$current = Get-Content -LiteralPath $statePath -Raw -Encoding UTF8 | ConvertFrom-Json
if ($current.id -ne $s.id) { throw 'Session state changed; retained.' }
Remove-Item -LiteralPath $statePath
if ($possibleStartGap -or $appRunning -or $total -eq 0) { Write-Warning 'Export may be incomplete; see manifest.json. Prefer normal application shutdown before export.' }
Write-Host "Created: $zip"
Write-Host 'Review before sharing: selected log lines can still contain private identifiers.'
)) { throw 'Config pid_file does not match data directory.' }
        Assert-KRPlainPath $config
        if (@(Get-Process -Name KRSearch,RatsSearch -ErrorAction SilentlyContinue).Count) { throw 'New GUI owner appeared; refusing stopwait.' }
        $check = Get-KROwnedProcess $daemonId
        if (-not $check) { throw 'Daemon identity changed immediately before stopwait.' }
        $check.Dispose()
        $stopProcess = Start-Process -FilePath $d.Path -ArgumentList ('--config "' + $config + '" --stopwait') -WindowStyle Hidden -PassThru
        try {
            if (-not $stopProcess.WaitForExit(30000) -or -not $d.WaitForExit(15000)) { throw "Daemon PID $($d.Id) did not stop; state retained. No force kill." }
            $stopOutcomes.daemon = "stopwait exit=$($stopProcess.ExitCode)"
        } finally { $stopProcess.Dispose() }
    } finally { $d.Dispose() }
}
if (@(Get-Process -Name KRSearch,RatsSearch,krsearchd,searchd -ErrorAction SilentlyContinue).Count) { throw 'A GUI/daemon is still running; no export/cleanup performed.' }
$endFile = Join-Path $folder 'end.txt'
if (-not (Test-Path -LiteralPath $endFile)) { Write-KRNewFile $endFile ([DateTimeOffset]::Now.ToString('o')) }
$to = [DateTimeOffset]::Parse([IO.File]::ReadAllText($endFile), [Globalization.CultureInfo]::InvariantCulture)
$done = Join-Path $folder 'monitor.done'
$monitor = Get-KROwnedProcess $s.monitor
if ($monitor) {
    try {
        if (-not $monitor.WaitForExit(30000)) {
            # Only the exact registered monitoring process is safe to force-stop.
            $check = Get-KROwnedProcess $s.monitor
            if (-not $check) { throw 'Monitor identity changed; retry Stop.' }
            try { $check.Kill(); if (-not $check.WaitForExit(10000)) { throw 'Monitor exit not confirmed.' } } finally { $check.Dispose() }
            $stopOutcomes.monitor = 'forced'
        } else { $stopOutcomes.monitor = 'graceful' }
    } finally { $monitor.Dispose() }
}
# Legacy state or a partially written state: refuse an unidentified matching worker.
$unverifiedWorkers = @(Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" -ErrorAction Stop |
    Where-Object { $_.ProcessId -ne $PID -and $_.CommandLine -and $_.CommandLine.IndexOf($folder,[StringComparison]::OrdinalIgnoreCase) -ge 0 -and $_.CommandLine -match 'monitor-diagnostics\.ps1' })
if ($unverifiedWorkers.Count) { throw "Unverified monitor PID $($unverifiedWorkers.ProcessId -join ', '); state retained." }
$monitorStatus = if ($stopOutcomes.monitor -eq 'forced') { 'forced' } elseif (Test-Path -LiteralPath $done) { (Get-Content -LiteralPath $done -Raw).Trim() } else { 'exitedWithoutMarker' }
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
$pattern = 'Crawler (?:mode (?:begin|report|carry)|admission|queue load|slot load|retry|metadata aggregate|metadata limits|stats:|DHT:|discovery epoch)|DHT crawler (?:started|stopped)|Spider pool applied|DHT (?:traffic|get_peers|RPC|routing)|BEP51.*(?:stats|summary)|BT (?:state|connections|socket error|inbound stats|metadata totals|metadata milestone totals)|Public tracker stats|Swarm queue totals|Swarm persistence totals|BEP33 (?:stats|totals)|Rats P2P overlay|Manticore (?:owned daemon verified|shutdown)|Executing verified stopwait|Log budget applied|Metadata detail logging|\[App\] Version|\[Application\] (?:starting|stopping)|\[WARN\s*\]|\[ERROR\s*\]'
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
    monitorStatus=$monitorStatus; stopOutcomes=$stopOutcomes; appRunningAtExport=$appRunning; possibleStartGap=$possibleStartGap; earliestAvailable=$earliest;
    latestAvailable=$latest; exportedLines=$total; files=$manifestFiles; intervalSeconds=$s.intervalSeconds;
    note='Log time is local. Retention/rotation, buffering, restart or live export may leave gaps. No guarantee of completeness or anonymization.' }
$sessionNames = @('start.txt','end.txt','process.csv','network.csv','settings-before.json','settings-after.json','db-before.csv','db-after.csv','monitor.started','monitor.done','monitor-error.txt','launch-error.txt','app.identity.json','daemon.identity.json')
$manifest.missingSessionFiles = @($sessionNames | Where-Object { -not (Test-Path -LiteralPath (Join-Path $folder $_) -PathType Leaf) })
$manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $stage 'manifest.json') -Encoding UTF8
$sourceCopies = @{}
foreach ($name in $sessionNames) {
    $source = Join-Path $folder $name
    if (Test-Path -LiteralPath $source -PathType Leaf) {
        Assert-KRPlainPath $source
        Copy-Item -LiteralPath $source -Destination $stage
        $sourceCopies[$name] = $source
    }
}
$stageFiles = @(Get-ChildItem -LiteralPath $stage -File)
Compress-Archive -LiteralPath @($stageFiles | ForEach-Object { $_.FullName }) -DestinationPath $zip -CompressionLevel Optimal
# Confirm every archive entry before deleting anything. Keep ZIP and inputs on error.
$verified = Confirm-KRArchive $zip $stageFiles
foreach ($file in $stageFiles) { Remove-KRVerifiedCopy $file.FullName $verified[$file.Name] }
if (-not @(Get-ChildItem -LiteralPath $stage -Force).Count) { Remove-Item -LiteralPath $stage }
foreach ($name in $sourceCopies.Keys) { Remove-KRVerifiedCopy $sourceCopies[$name] $verified[$name] }
# Remove only this session's own control files after process exit and verified ZIP.
if (Test-Path -LiteralPath $detailPath) {
    if ([IO.File]::ReadAllText($detailPath) -ne $s.id) { throw 'Detail flag belongs to another session; retained.' }
    Remove-Item -LiteralPath $detailPath
}
$current = Get-Content -LiteralPath $statePath -Raw -Encoding UTF8 | ConvertFrom-Json
if ($current.id -ne $s.id) { throw 'Session state changed; retained.' }
Remove-Item -LiteralPath $statePath
if ($possibleStartGap -or $appRunning -or $total -eq 0) { Write-Warning 'Export may be incomplete; see manifest.json. Prefer normal application shutdown before export.' }
Write-Host "Created: $zip"
Write-Host 'Review before sharing: selected log lines can still contain private identifiers.'
