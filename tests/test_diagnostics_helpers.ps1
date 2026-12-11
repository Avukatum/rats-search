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
    Write-Host 'Diagnostic helper regression tests passed.'
} finally {
    # Only the unique synthetic test directory, not real diagnostics.
    Remove-Item -LiteralPath $root -Recurse -Force
}
