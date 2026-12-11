# Windows PowerShell 5.1. Synthetic data only, never touches application data.
$ErrorActionPreference = 'Stop'
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'scripts\diagnostics-common.ps1')
$root = Join-Path ([IO.Path]::GetTempPath()) ('krats-diagnostic-test-' + [guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($root) | Out-Null
try {
    $sample = Join-Path $root 'sample.txt'
    $zip = Join-Path $root 'test.zip'
    Write-KRNewFile $sample 'original data'
    Compress-Archive -LiteralPath $sample -DestinationPath $zip
    $hashes = Confirm-KRArchive $zip @((Get-Item -LiteralPath $sample))
    if (-not $hashes['sample.txt']) { throw 'Missing verified entry.' }
    [IO.File]::WriteAllText($sample,'changed data')
    Remove-KRVerifiedCopy $sample $hashes['sample.txt']
    if (-not (Test-Path -LiteralPath $sample)) { throw 'Changed source was deleted.' }
    $failed = $false
    try { $null = Confirm-KRArchive $zip @((Get-Item -LiteralPath $sample)) } catch { $failed = $true }
    if (-not $failed) { throw 'Archive mismatch was accepted.' }
    [IO.File]::WriteAllText($sample,'original data')
    $hashes = Confirm-KRArchive $zip @((Get-Item -LiteralPath $sample))
    Remove-KRVerifiedCopy $sample $hashes['sample.txt']
    if (Test-Path -LiteralPath $sample) { throw 'Verified copy was not removed.' }
    $self = Get-Process -Id $PID
    try {
        $id = Get-KRIdentity $self
        $owned = Get-KROwnedProcess $id
        if (-not $owned) { throw 'Process identity not recognized.' }
        $owned.Dispose()
        $id.startTicks = ([long]$id.startTicks - 1).ToString()
        $wrong = Get-KROwnedProcess $id
        if ($wrong) { $wrong.Dispose(); throw 'Stale process identity accepted.' }
    } finally { $self.Dispose() }
    if (-not (Test-KRDaemonConfig 'krsearchd.exe --config "C:/test space/sphinx.conf"' 'C:\test space')) { throw 'Config slash normalization failed.' }
    if (Test-KRDaemonConfig 'krsearchd.exe --config "C:/other/sphinx.conf"' 'C:\test space') { throw 'Foreign config accepted.' }
    # Synthetic abandoned state and flag: recovery preserves both and raw logs.
    $data = Join-Path $root 'data'
    $out = Join-Path $root 'recovery'
    [IO.Directory]::CreateDirectory($data) | Out-Null
    $state = Join-Path $data 'krats-diagnostics-session.json'
    $flag = Join-Path $data 'krats-detailed-logging.flag'
    $raw = Join-Path $data 'rats-search.log'
    # Exercise the actual File.Replace call in Windows PowerShell 5.1 twice.
    $updatePath = Join-Path $data 'session update with spaces.json'
    Write-KRNewFile $updatePath '{"step":0}'
    Save-KRSession $updatePath ([ordered]@{ step=1; monitor=@{ pid=123; startTicks='123456789012345678' } })
    $updated = Get-Content -LiteralPath $updatePath -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($updated.step -ne 1 -or $updated.monitor.pid -ne 123 -or $updated.monitor.startTicks -ne '123456789012345678') { throw 'First state replacement failed.' }
    Save-KRSession $updatePath ([ordered]@{ step=2; app=@{ pid=456 } })
    $updated = Get-Content -LiteralPath $updatePath -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($updated.step -ne 2 -or $updated.app.pid -ne 456) { throw 'Second state replacement failed.' }
    if (@(Get-ChildItem -LiteralPath $data -File | Where-Object { $_.Name -like 'session update with spaces.json.*' }).Count) { throw 'Unexpected temporary session update files.' }

    Write-KRNewFile $state 'synthetic interrupted state'
    Write-KRNewFile $flag 'synthetic flag'
    Write-KRNewFile $raw 'raw log must remain'
    $lock = Enter-KRDiagnosticsLock $data
    try {
        $blocked = $false
        try { $otherLock = Enter-KRDiagnosticsLock $data; $otherLock.Dispose() } catch { $blocked = $true }
        if (-not $blocked) { throw 'Concurrent diagnostics operation was accepted.' }
        Save-KRInterruptedSession $data $out
        if ((Test-Path -LiteralPath $state) -or (Test-Path -LiteralPath $flag)) { throw 'Stale controls were not released.' }
        $saved = @(Get-ChildItem -LiteralPath $out -Directory)
        if ($saved.Count -ne 1 -or [IO.File]::ReadAllText((Join-Path $saved[0].FullName 'krats-diagnostics-session.json')) -ne 'synthetic interrupted state' -or
            [IO.File]::ReadAllText((Join-Path $saved[0].FullName 'krats-detailed-logging.flag')) -ne 'synthetic flag') { throw 'Recovery records were not preserved.' }
        if ([IO.File]::ReadAllText($raw) -ne 'raw log must remain') { throw 'Raw log changed.' }
        Write-KRNewFile $flag 'orphan flag'
        Save-KRInterruptedSession $data $out
        if (Test-Path -LiteralPath $flag) { throw 'Orphan flag still blocks Start.' }
    } finally { $lock.Dispose() }
    $lock = Enter-KRDiagnosticsLock $data
    $lock.Dispose()
    Write-Host 'Diagnostic helper regression tests passed.'
} finally {
    # Only the unique synthetic test directory, not real diagnostics.
    Remove-Item -LiteralPath $root -Recurse -Force
}
