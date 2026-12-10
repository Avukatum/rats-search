# Windows PowerShell 5.1. Run in the KRatsSearch package root.
[CmdletBinding()]
param(
    [string]$DataDirectory,
    [string]$OutputDirectory = [Environment]::GetFolderPath('Desktop'),
    [switch]$Standard,
    [ValidateRange(15,3600)][int]$IntervalSeconds = 60,
    [string]$ExternalTarget = '1.1.1.1'
)
$ErrorActionPreference = 'Stop'
$helper = Join-Path $PSScriptRoot 'diagnostics\diagnostics-common.ps1'
if (-not (Test-Path -LiteralPath $helper)) { $helper = Join-Path $PSScriptRoot 'diagnostics-common.ps1' }
. $helper
$DataDirectory = Resolve-KRDataDirectory $DataDirectory
$statePath = Join-Path $DataDirectory 'krats-diagnostics-session.json'
$detailPath = Join-Path $DataDirectory 'krats-detailed-logging.flag'
if ((Test-Path -LiteralPath $statePath) -or (Test-Path -LiteralPath $detailPath)) {
    throw 'A diagnostics session or detail flag already exists. Stop the previous session first; do not overwrite it.'
}
$id = [guid]::NewGuid().ToString('N')
$folder = Join-Path $OutputDirectory ("KRats-v21.2-" + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + $id.Substring(0,8))
New-Item -ItemType Directory -Path $folder | Out-Null
$folder = (Resolve-Path -LiteralPath $folder).Path
$start = [DateTimeOffset]::Now
$session = [ordered]@{ id=$id; folder=$folder; from=$start.ToString('o'); detailed=(-not $Standard); intervalSeconds=$IntervalSeconds; externalProbe=([bool]$ExternalTarget) }
$stateOwned = $false
$detailOwned = $false
try {
    Write-KRNewFile $statePath ($session | ConvertTo-Json -Depth 3)
    $stateOwned = $true
    Write-KRNewFile (Join-Path $folder 'start.txt') ($start.ToString('o'))
    Save-KRSnapshot $DataDirectory $folder 'before'
    $worker = Join-Path (Split-Path -Parent $helper) 'monitor-diagnostics.ps1'
    if (-not (Test-Path -LiteralPath $worker)) { throw 'Monitor script not found.' }
    if (-not $Standard) {
        Write-KRNewFile $detailPath $id
        $detailOwned = $true
    }
    # ExternalTarget must be a hostname or numeric address, not command text.
    if ($ExternalTarget -and $ExternalTarget -notmatch '^[A-Za-z0-9.:-]+$') { throw 'Invalid external probe target.' }
    $argsText = '-NoProfile -File "' + $worker + '" -SessionDirectory "' + $folder + '" -IntervalSeconds ' + $IntervalSeconds
    if ($ExternalTarget) { $argsText += ' -ExternalTarget "' + $ExternalTarget + '"' }
    $workerProcess = Start-Process -FilePath 'powershell.exe' -ArgumentList $argsText -WindowStyle Hidden -PassThru -ErrorAction Stop
    try {
        $startedFile = Join-Path $folder 'monitor.started'
        for ($i=0; $i -lt 10 -and -not (Test-Path -LiteralPath $startedFile) -and -not $workerProcess.HasExited; $i++) {
            Start-Sleep -Milliseconds 500
        }
        if ($workerProcess.HasExited) { throw 'Monitor process exited before starting; inspect script execution policy and session files.' }
        if (-not (Test-Path -LiteralPath $startedFile)) { Write-Warning 'Monitor start not confirmed; inspect the session folder.' }
    } finally { $workerProcess.Dispose() }
} catch {
    if ($detailOwned -and (Test-Path -LiteralPath $detailPath) -and ([IO.File]::ReadAllText($detailPath) -eq $id)) { Remove-Item -LiteralPath $detailPath }
    if ($stateOwned) { Remove-Item -LiteralPath $statePath }
    throw
}
Write-Host "Diagnostics started: $folder"
Write-Host "Detailed metadata logging: $(-not $Standard). Application notices the flag within its timer interval."
Write-Host 'For final counters, close KRats Search normally before running Stop-Diagnostics.ps1.'
