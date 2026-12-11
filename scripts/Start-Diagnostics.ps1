# Windows PowerShell 5.1. Run from any working directory.
[CmdletBinding()]
param(
    [string]$DataDirectory,
    [string]$OutputDirectory,
    [switch]$Standard,
    [ValidateRange(15,3600)][int]$IntervalSeconds = 60,
    [string]$ExternalTarget = '1.1.1.1',
    [switch]$NoPause
)
$ErrorActionPreference = 'Stop'
# Resolve the script directory only after parameter binding (-File / Explorer).
$scriptDirectory = $PSScriptRoot
if (-not $scriptDirectory) { $scriptDirectory = Split-Path -Parent $MyInvocation.MyCommand.Path }
try {
    if (-not $scriptDirectory) { throw 'Cannot determine diagnostics script directory.' }
    if (-not $OutputDirectory) { $OutputDirectory = Join-Path $scriptDirectory 'diagnostic-results' }
$helper = Join-Path $scriptDirectory 'diagnostics\diagnostics-common.ps1'
if (-not (Test-Path -LiteralPath $helper)) { $helper = Join-Path $scriptDirectory 'diagnostics-common.ps1' }
. $helper
$explicitData = [bool]$DataDirectory
$DataDirectory = Resolve-KRDataDirectory $DataDirectory
$operationLock = Enter-KRDiagnosticsLock $DataDirectory
try {
$exe = Join-Path $scriptDirectory 'KRSearch.exe'
$daemon = Join-Path $scriptDirectory 'krsearchd.exe'
$worker = Join-Path (Split-Path -Parent $helper) 'monitor-diagnostics.ps1'
foreach ($path in @($exe,$daemon,$worker,$helper)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required package file not found: $path" }
}
if ($ExternalTarget -and $ExternalTarget -notmatch '^[A-Za-z0-9.:-]+$') { throw 'Invalid external probe target.' }
$statePath = Join-Path $DataDirectory 'krats-diagnostics-session.json'
$detailPath = Join-Path $DataDirectory 'krats-detailed-logging.flag'
if (-not [IO.Path]::IsPathRooted($OutputDirectory)) { $OutputDirectory = Join-Path $scriptDirectory $OutputDirectory }
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
Stop-KRAbandonedMonitors $DataDirectory $worker
if ((Test-Path -LiteralPath $statePath) -or (Test-Path -LiteralPath $detailPath)) {
    Write-Host 'Recovering interrupted diagnostics session...'
    Save-KRInterruptedSession $DataDirectory $OutputDirectory
}
# Conservative preflight: refuse any existing KRats/Rats or Manticore process.
# Never terminate a different installation to make this session start.
$conflicts = @(Get-Process -Name KRSearch,RatsSearch,krsearchd,searchd -ErrorAction SilentlyContinue)
if ($conflicts.Count) { throw "Existing application/daemon process (PID $($conflicts.Id -join ', ')). Close it normally first." }
Assert-KRPlainPath $OutputDirectory
[IO.Directory]::CreateDirectory($OutputDirectory) | Out-Null
$id = [guid]::NewGuid().ToString('N')
$folder = Join-Path $OutputDirectory ("KRats-" + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + $id.Substring(0,8))
New-Item -ItemType Directory -Path $folder | Out-Null
$folder = (Resolve-Path -LiteralPath $folder).Path
$start = [DateTimeOffset]::Now
$session = [ordered]@{ id=$id; folder=$folder; from=$start.ToString('o'); detailed=(-not $Standard); intervalSeconds=$IntervalSeconds; externalProbe=([bool]$ExternalTarget);
    dataDirectory=$DataDirectory; appExe=$exe; daemonExe=$daemon; workerScript=$worker; monitor=$null; app=$null; launchError=$null }
$workerProcess = $null; $appProcess = $null; $stateOwned = $false
try {
    # Probe the data directory without touching existing user files.
    $probe = Join-Path $DataDirectory ('krats-write-probe-' + $id + '.tmp')
    Write-KRNewFile $probe $id
    Remove-Item -LiteralPath $probe
    Write-KRNewFile (Join-Path $folder 'session.owner') $id
    Write-KRNewFile (Join-Path $folder 'start.txt') ($start.ToString('o'))
    Write-Host 'Collecting initial settings and database inventory...'
    Save-KRSnapshot $DataDirectory $folder 'before'
    Write-KRNewFile $statePath ($session | ConvertTo-Json -Depth 6)
    $stateOwned = $true
    if (-not $Standard) { Write-KRNewFile $detailPath $id }
    $argsText = '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "' + $worker + '" -SessionDirectory "' + $folder + '" -DataDirectory "' + $DataDirectory + '" -DaemonExe "' + $daemon + '" -IntervalSeconds ' + $IntervalSeconds
    if ($ExternalTarget) { $argsText += ' -ExternalTarget "' + $ExternalTarget + '"' }
    Write-Host 'Starting diagnostic monitor...'
    $workerProcess = Start-Process -FilePath (Join-Path $PSHOME 'powershell.exe') -ArgumentList $argsText -WorkingDirectory $scriptDirectory -WindowStyle Hidden -RedirectStandardOutput (Join-Path $folder 'monitor.stdout.txt') -RedirectStandardError (Join-Path $folder 'monitor.stderr.txt') -PassThru
    $session.monitor = Get-KRIdentity $workerProcess
    Save-KRSession $statePath $session
    $startedFile = Join-Path $folder 'monitor.started'
    $ready = $false
    for ($i=0; $i -lt 40 -and -not $workerProcess.HasExited; $i++) {
        if (Test-Path -LiteralPath $startedFile -PathType Leaf) {
            try {
                $marker = Get-Content -LiteralPath $startedFile -Raw -Encoding UTF8 | ConvertFrom-Json
                $ready = Test-KRIdentity $marker $session.monitor
            } catch { }
            if ($ready) { break }
        }
        Start-Sleep -Milliseconds 250
    }
    if (-not $ready -or $workerProcess.HasExited) { throw "Monitor readiness not confirmed; application not launched. See monitor.stderr.txt and monitor-error.txt in $folder." }
    $conflicts = @(Get-Process -Name KRSearch,RatsSearch,krsearchd,searchd -ErrorAction SilentlyContinue)
    if ($conflicts.Count) { throw 'An application/daemon appeared during startup; refusing to launch another.' }
    # The app remembers explicit --data-dir. Omit it for normal saved/default dataDir.
    $launch = @{ FilePath=$exe; WorkingDirectory=$scriptDirectory; PassThru=$true }
    if ($explicitData) { $launch.ArgumentList = '--data-dir "' + $DataDirectory + '"' }
    Write-Host 'Launching KRats Search...'
    $appProcess = Start-Process @launch
    $session.app = Get-KRIdentity $appProcess
    Write-KRNewFile (Join-Path $folder 'app.identity.json') ($session.app | ConvertTo-Json)
    Save-KRSession $statePath $session
    Start-Sleep -Milliseconds 500
    if ($appProcess.HasExited) { throw 'Application exited immediately; inspect diagnostics and run Stop.' }
} catch {
    $session.launchError = $_.ToString()
    if ($stateOwned) {
        try { Save-KRSession $statePath $session } catch { Write-Warning "Session update failed: $_" }
        try { Write-KRNewFile (Join-Path $folder 'launch-error.txt') $session.launchError } catch { }
        # If no app was launched, request/confirm worker exit. Never kill GUI/DB.
        if ($workerProcess -and -not $appProcess) {
            try {
                $end = Join-Path $folder 'end.txt'
                if (-not (Test-Path -LiteralPath $end)) { Write-KRNewFile $end ([DateTimeOffset]::Now.ToString('o')) }
                if (-not $workerProcess.WaitForExit(10000)) { $workerProcess.Kill(); $workerProcess.WaitForExit(5000) | Out-Null }
            } catch { Write-Warning "Worker exit not confirmed: $_" }
        }
        Write-Warning "Session retained at $folder; run Stop-Diagnostics.ps1 with the same data directory."
    }
    throw
} finally {
    if ($workerProcess) { $workerProcess.Dispose() }
    if ($appProcess) { $appProcess.Dispose() }
}
Write-Host "Diagnostics started: $folder"
Write-Host "Application launched (PID $($session.app.pid)); detailed logging: $(-not $Standard)."
Write-Host 'Close KRats Search normally, then run Stop-Diagnostics.ps1.'
} finally { $operationLock.Dispose() }
} catch {
    Write-Host ("Diagnostics failed: " + $_.Exception.Message) -ForegroundColor Red
    throw
} finally {
    # Right-click Run with PowerShell closes its console when the script ends.
    # Keep the result visible; CMD launchers and automation supply -NoPause.
    if (-not $NoPause) {
        try { $null = Read-Host 'Press Enter to close this diagnostics operation' } catch { }
    }
}
