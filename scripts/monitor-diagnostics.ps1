# Windows PowerShell 5.1. Only samples, never terminates application processes.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$SessionDirectory,
    [ValidateRange(15,3600)][int]$IntervalSeconds = 60,
    [string]$ExternalTarget
)
$ErrorActionPreference = 'Stop'
$stop = Join-Path $SessionDirectory 'end.txt'
$done = Join-Path $SessionDirectory 'monitor.done'
$processCsv = Join-Path $SessionDirectory 'process.csv'
$networkCsv = Join-Path $SessionDirectory 'network.csv'
$ping = New-Object System.Net.NetworkInformation.Ping
try {
    [DateTimeOffset]::Now.ToString('o') | Set-Content -LiteralPath (Join-Path $SessionDirectory 'monitor.started') -Encoding ASCII
    while (-not (Test-Path -LiteralPath $stop)) {
        $now = [DateTimeOffset]::Now.ToString('o')
        $rows = foreach ($proc in @(Get-Process -Name KRSearch,RatsSearch,krsearchd,searchd -ErrorAction SilentlyContinue)) {
            try {
                $tcp = 'unknown'; $syn = 'unknown'; $est = 'unknown'; $wait = 'unknown'
                try {
                    $connections = @(Get-NetTCPConnection -OwningProcess $proc.Id -ErrorAction Stop)
                    $tcp = $connections.Count
                    $syn = @($connections | Where-Object State -eq 'SynSent').Count
                    $est = @($connections | Where-Object State -eq 'Established').Count
                    $wait = @($connections | Where-Object State -eq 'TimeWait').Count
                } catch { }
                [pscustomobject]@{ timestamp=$now; name=$proc.ProcessName; pid=$proc.Id; startUtc=$proc.StartTime.ToUniversalTime().ToString('o');
                    cpuSeconds=$proc.TotalProcessorTime.TotalSeconds; workingSetBytes=$proc.WorkingSet64; privateBytes=$proc.PrivateMemorySize64;
                    handles=$proc.HandleCount; threads=$proc.Threads.Count; tcpRows=$tcp; synSent=$syn; established=$est; timeWait=$wait }
            } catch { Write-Warning "Process sample unavailable: $_" }
            finally { $proc.Dispose() }
        }
        if ($rows) { $rows | Export-Csv -LiteralPath $processCsv -NoTypeInformation -Encoding UTF8 -Append }
        $gateway = $null
        try {
            $route = Get-NetRoute -AddressFamily IPv4 -DestinationPrefix '0.0.0.0/0' -ErrorAction Stop |
                Where-Object { $_.NextHop -ne '0.0.0.0' } | Sort-Object RouteMetric | Select-Object -First 1
            if ($route) { $gateway = $route.NextHop }
        } catch { }
        $targets = [ordered]@{ gateway=$gateway }
        if ($ExternalTarget) { $targets.external = $ExternalTarget }
        foreach ($label in $targets.Keys) {
            $status = 'unavailable'; $ms = $null
            if ($targets[$label]) {
                try {
                    $reply = $ping.Send([string]$targets[$label], 1000)
                    $status = $reply.Status.ToString()
                    if ($reply.Status -eq [Net.NetworkInformation.IPStatus]::Success) { $ms = $reply.RoundtripTime }
                } catch { $status = 'probeError' }
            }
            [pscustomobject]@{ timestamp=[DateTimeOffset]::Now.ToString('o'); target=$label; status=$status; latencyMs=$ms } |
                Export-Csv -LiteralPath $networkCsv -NoTypeInformation -Encoding UTF8 -Append
        }
        for ($i=0; $i -lt $IntervalSeconds -and -not (Test-Path -LiteralPath $stop); $i++) { Start-Sleep -Seconds 1 }
    }
    'ok' | Set-Content -LiteralPath $done -Encoding ASCII
} catch {
    $_.ToString() | Set-Content -LiteralPath (Join-Path $SessionDirectory 'monitor-error.txt') -Encoding UTF8
    'error' | Set-Content -LiteralPath $done -Encoding ASCII
} finally { $ping.Dispose() }
