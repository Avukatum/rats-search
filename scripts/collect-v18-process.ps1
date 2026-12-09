# Windows PowerShell 5.1. No network probes and no process termination.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$OutputCsv,
    [ValidateRange(15,3600)][int]$IntervalSeconds = 60,
    [ValidateRange(1,1440)][int]$Samples = 720,
    [switch]$TcpStates
)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $OutputCsv) { throw 'Output already exists; choose a new file.' }
for ($i=0; $i -lt $Samples; $i++) {
    $timestamp = [DateTimeOffset]::Now.ToString('o')
    $procs = @(Get-Process -Name KRSearch,RatsSearch,krsearchd,searchd -ErrorAction SilentlyContinue)
    $rows = foreach ($proc in $procs) {
        try {
            $pidValue = $proc.Id
            $cpu = $proc.TotalProcessorTime.TotalSeconds
            $start = $proc.StartTime.ToUniversalTime().ToString('o')
            $ws = $proc.WorkingSet64
            $private = $proc.PrivateMemorySize64
            $handles = $proc.HandleCount
            $threads = $proc.Threads.Count
            $tcp = 'unknown'; $syn = 'unknown'; $est = 'unknown'; $wait = 'unknown'
            if ($TcpStates) {
                try {
                    $connections = @(Get-NetTCPConnection -OwningProcess $pidValue -ErrorAction Stop)
                    $tcp = $connections.Count
                    $syn = @($connections | Where-Object State -eq 'SynSent').Count
                    $est = @($connections | Where-Object State -eq 'Established').Count
                    $wait = @($connections | Where-Object State -eq 'TimeWait').Count
                } catch { }
            }
            [pscustomobject]@{ timestamp=$timestamp; name=$proc.ProcessName; pid=$pidValue;
                startUtc=$start; cpuSeconds=$cpu; workingSetBytes=$ws; privateBytes=$private;
                handles=$handles; threads=$threads; tcpRows=$tcp; synSent=$syn; established=$est; timeWait=$wait }
        } catch { Write-Warning ('Process disappeared or could not be inspected: '+$proc.Id) }
        finally { $proc.Dispose() }
    }
    if ($rows) { $rows | Export-Csv -LiteralPath $OutputCsv -NoTypeInformation -Encoding UTF8 -Append }
    if ($i+1 -lt $Samples) { Start-Sleep -Seconds $IntervalSeconds }
}
