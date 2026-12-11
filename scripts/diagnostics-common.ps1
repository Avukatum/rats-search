# Windows PowerShell 5.1; dot-source from the packaged scripts.
function Resolve-KRDataDirectory([string]$Path) {
    if (-not $Path) {
        $key = Get-ItemProperty -LiteralPath 'HKCU:\Software\RatsSearch\RatsSearch' -ErrorAction SilentlyContinue
        if ($key) { $Path = $key.dataDirectory }
        if (-not $Path) { $Path = Join-Path $env:APPDATA 'Rats Search' }
    }
    if (-not (Test-Path -LiteralPath $Path -PathType Container)) { throw "Data directory does not exist: $Path" }
    (Resolve-Path -LiteralPath $Path).Path
}
function Write-KRNewFile([string]$Path, [string]$Text) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
    try {
        $bytes = [Text.UTF8Encoding]::new($false).GetBytes($Text)
        $stream.Write($bytes, 0, $bytes.Length)
    } finally { $stream.Dispose() }
}
function Save-KRSnapshot([string]$DataDirectory, [string]$Folder, [string]$Phase) {
    $cfg = Join-Path $DataDirectory 'rats.json'
    if (Test-Path -LiteralPath $cfg -PathType Leaf) {
        try {
            $c = Get-Content -LiteralPath $cfg -Raw -Encoding UTF8 | ConvertFrom-Json
            $safe = [ordered]@{}
            foreach ($k in @('indexer','announceDiscoveryEnabled','getPeersDiscoveryEnabled','bep51Enabled','bep33Enabled','trackers','ratsP2pEnabled','logMaxSizeMb')) {
                $safe[$k] = $c.$k
            }
            $safe.spider = [ordered]@{}
            foreach ($k in @('metadataGetPeersTimeoutSecs','metadataAnnounceSampleTimeoutSecs','metadataConcurrency','metadataQueueSize','poolSize')) {
                $safe.spider[$k] = $c.spider.$k
            }
            $safe | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $Folder ("settings-$Phase.json")) -Encoding UTF8
        } catch { Write-Warning "Settings snapshot unavailable: $_" }
    }
    $db = Join-Path $DataDirectory 'database'
    if (Test-Path -LiteralPath $db -PathType Container) {
        try {
            Get-ChildItem -LiteralPath $db -File -Recurse -ErrorAction Stop | ForEach-Object {
                [pscustomobject]@{ relativePath=$_.FullName.Substring($db.Length).TrimStart([char[]]@('\','/')); bytes=$_.Length; modifiedUtc=$_.LastWriteTimeUtc.ToString('o') }
            } | Export-Csv -LiteralPath (Join-Path $Folder ("db-$Phase.csv")) -NoTypeInformation -Encoding UTF8
        } catch { Write-Warning "Database inventory incomplete: $_" }
    }
}

# Reject reparse points, including ancestors: do not archive/delete through links.
function Assert-KRPlainPath([string]$Path) {
    $p = [IO.Path]::GetFullPath($Path)
    while ($p) {
        if (Test-Path -LiteralPath $p) {
            $item = Get-Item -LiteralPath $p -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point is not supported: $p" }
        }
        $parent = Split-Path -Parent $p
        if (-not $parent -or $parent -eq $p) { break }
        $p = $parent
    }
}
function Get-KRIdentity($Process) {
    $Process.Refresh()
    if ($Process.HasExited -or -not $Process.Path) { throw "Cannot identify process $($Process.Id)" }
    [pscustomobject]@{ pid=$Process.Id; startTicks=$Process.StartTime.ToUniversalTime().Ticks.ToString(); exe=$Process.Path }
}
function Get-KROwnedProcess($Identity) {
    if (-not $Identity) { return }
    $p = Get-Process -Id ([int]$Identity.pid) -ErrorAction SilentlyContinue
    if (-not $p) { return }
    try {
        # Hold a process handle while inspecting/acting, not just a numeric PID.
        $null = $p.Handle
        $actual = Get-KRIdentity $p
        if ($actual.startTicks -ne [string]$Identity.startTicks -or $actual.exe -ne $Identity.exe) {
            $p.Dispose()
            return
        }
        $p
    } catch { $p.Dispose(); throw }
}
function Test-KRIdentity($A,$B) {
    $A -and $B -and $A.pid -eq $B.pid -and [string]$A.startTicks -eq [string]$B.startTicks -and $A.exe -eq $B.exe
}
function Save-KRSession([string]$Path,$Session) {
    $tmp = $Path + '.' + [guid]::NewGuid().ToString('N') + '.tmp'
    # Windows PowerShell 5.1 can coerce a null string argument to an empty path.
    # Supply a real, unique backup path on the same volume instead.
    $backup = $tmp + '.bak'
    Write-KRNewFile $tmp ($Session | ConvertTo-Json -Depth 6)
    try {
        [IO.File]::Replace($tmp,$Path,$backup)
        # Replacement succeeded; the backup is only the previous control record.
        try { Remove-Item -LiteralPath $backup -ErrorAction Stop }
        catch { Write-Warning "Previous session control backup retained: $backup" }
    } finally {
        if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp }
    }
}
function Test-KRDaemonConfig([string]$CommandLine,[string]$DataDirectory) {
    if (-not $CommandLine) { return $false }
    $config = (Join-Path $DataDirectory 'sphinx.conf').Replace('/','\')
    $cmd = $CommandLine.Replace('/','\')
    $cmd -match ('(?i)(?:^|\s)--config\s+(?:"' + [regex]::Escape($config) + '"|' + [regex]::Escape($config) + '(?=\s|$))')
}
function Get-KRDaemonIdentity([string]$DataDirectory,[string]$DaemonExe,$AppIdentity) {
    $app = Get-KROwnedProcess $AppIdentity
    if (-not $app) { return }
    try {
        $pidFile = Join-Path $DataDirectory 'searchd.pid'
        if (-not (Test-Path -LiteralPath $pidFile -PathType Leaf)) { return }
        $daemonPid = 0
        if (-not [int]::TryParse(([IO.File]::ReadAllText($pidFile)).Trim(),[ref]$daemonPid) -or $daemonPid -le 0) { return }
        $p = Get-Process -Id $daemonPid -ErrorAction SilentlyContinue
        if (-not $p) { return }
        try {
            $id = Get-KRIdentity $p
            if ($id.exe -ne $DaemonExe -or [long]$id.startTicks -lt [long]$AppIdentity.startTicks) { return }
            $info = Get-CimInstance Win32_Process -Filter "ProcessId=$daemonPid" -ErrorAction Stop
            if (-not (Test-KRDaemonConfig $info.CommandLine $DataDirectory)) { return }
            $id
        } finally { $p.Dispose() }
    } finally { $app.Dispose() }
}
function Get-KRStreamHash($Stream) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash($Stream)).Replace('-','') } finally { $sha.Dispose() }
}
function Confirm-KRArchive([string]$Zip,[object[]]$Files) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($Zip)
    $verified = @{}
    try {
        foreach ($file in $Files) {
            Write-Host ("  Verifying {0} ({1:N1} MiB)..." -f $file.Name,($file.Length / 1MB))
            Assert-KRPlainPath $file.FullName
            $entries = @($archive.Entries | Where-Object { $_.FullName -ceq $file.Name })
            if ($entries.Count -ne 1 -or $entries[0].Length -ne $file.Length) { throw "ZIP entry missing or length mismatch: $($file.Name)" }
            $stream = $entries[0].Open()
            try { $hash = Get-KRStreamHash $stream } finally { $stream.Dispose() }
            if ($hash -ne (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash) { throw "ZIP hash mismatch: $($file.Name)" }
            $verified[$file.Name] = $hash
        }
        if ($archive.Entries.Count -ne $Files.Count) { throw 'Unexpected ZIP entry count.' }
    } finally { $archive.Dispose() }
    $verified
}
function Remove-KRVerifiedCopy([string]$Path,[string]$Hash) {
    try {
        Assert-KRPlainPath $Path
        if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Hash) { throw 'File changed after archive verification.' }
        Remove-Item -LiteralPath $Path -ErrorAction Stop
    } catch { Write-Warning "Retained $Path : $_" }
}

# Exclusive handle serializes Start/Stop, including separate Explorer windows.
# The empty lock file is deliberately retained; only the handle represents a lock.
function Enter-KRDiagnosticsLock([string]$DataDirectory) {
    $path = Join-Path $DataDirectory 'krats-diagnostics.lock'
    Assert-KRPlainPath $path
    try { [IO.File]::Open($path,[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None) }
    catch { throw 'Another diagnostics operation is running, or its lock is inaccessible. Close that operation and retry.' }
}
function Assert-KRNoDiagnosticsProcesses {
    $apps = @(Get-Process -Name KRSearch,RatsSearch,krsearchd,searchd -ErrorAction SilentlyContinue)
    if ($apps.Count) { throw "Application/daemon still running (PID $($apps.Id -join ', ')). Close normally and run Stop." }
    $workers = @(Get-CimInstance Win32_Process -Filter "Name='powershell.exe' OR Name='pwsh.exe'" -OperationTimeoutSec 5 -ErrorAction Stop |
        Where-Object { $_.ProcessId -ne $PID -and $_.CommandLine -match '(?i)monitor-diagnostics\.ps1' })
    if ($workers.Count) { throw "Diagnostic monitor still running (PID $($workers.ProcessId -join ', ')). Run Stop to finish the active session." }
}
# Preserve stale control records separately; never delete or scan raw logs here.
# Caller holds the diagnostics lock. No process may be active.
function Save-KRInterruptedSession([string]$DataDirectory,[string]$OutputDirectory) {
    $state = Join-Path $DataDirectory 'krats-diagnostics-session.json'
    $flag = Join-Path $DataDirectory 'krats-detailed-logging.flag'
    $records = @($state,$flag | Where-Object { Test-Path -LiteralPath $_ })
    if (-not $records.Count) { return }
    Assert-KRNoDiagnosticsProcesses
    foreach ($path in $records) {
        Assert-KRPlainPath $path
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Invalid control file: $path" }
    }
    Assert-KRPlainPath $OutputDirectory
    $folder = Join-Path $OutputDirectory ('interrupted-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($folder) | Out-Null
    # Copy and verify both records first; do not remove originals on copy failure.
    $hashes = @{}
    foreach ($path in $records) {
        $target = Join-Path $folder ([IO.Path]::GetFileName($path))
        Copy-Item -LiteralPath $path -Destination $target -ErrorAction Stop
        $hashes[$path] = (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $hashes[$path]) { throw 'Recovery copy verification failed.' }
    }
    Write-KRNewFile (Join-Path $folder 'recovery.txt') 'Interrupted session control records preserved. Original session folder and application logs remain unchanged. No log export was performed; raw logs may rotate later.'
    Assert-KRNoDiagnosticsProcesses
    # Release flag first, then state; leave state if the flag cannot be released.
    foreach ($path in @($flag,$state)) {
        if ($hashes.ContainsKey($path)) {
            if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $hashes[$path]) { throw 'Control record changed during recovery.' }
            Remove-Item -LiteralPath $path -ErrorAction Stop
        }
    }
    Write-Warning "Interrupted session saved without log export: $folder"
}
