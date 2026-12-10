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
