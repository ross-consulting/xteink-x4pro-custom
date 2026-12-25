<#
Times page turns on a connected reader over USB. Open a book in the middle of a chapter first.
It turns pages forward, then the same number back. The turns count in the reading statistics.
  pwsh scripts/measure-page-turns.ps1 -Port COM5
#>
param(
    [Parameter(Mandatory)][string]$Port,
    [int]$Turns = 10,
    [int]$PauseMs = 1500
)

$serial = [System.IO.Ports.SerialPort]::new($Port, 115200)
$serial.NewLine = "`n"
$serial.ReadTimeout = 100
$serial.WriteTimeout = 1000
# Both lines stay off: the reader restarts when RTS is raised alone.
$serial.DtrEnable = $false
$serial.RtsEnable = $false

function Measure-Turn([string]$Key) {
    $serial.DiscardInBuffer()
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    $serial.WriteLine("CMD:KEY $Key")
    $detail = ''
    $accepted = $false
    while ($clock.ElapsedMilliseconds -lt 5000) {
        try { $line = $serial.ReadLine().Trim() } catch [TimeoutException] { continue }
        if ($line -eq 'KEY_OK') { $accepted = $true }
        if (-not $accepted) { continue }  # still an earlier page
        if ($line -match 'Page render') { $detail = $line -replace '^.*?Page render', 'Page render' }
        if ($line -match 'Rendered page in (\d+)ms') {
            return [pscustomobject]@{ Key = $Key; DeviceMs = [int]$Matches[1]
                TotalMs = $clock.ElapsedMilliseconds; Detail = $detail }
        }
    }
    Write-Warning "No page was drawn within 5 s after $Key."
}

try {
    $serial.Open()
    Start-Sleep -Milliseconds $PauseMs
    $results = foreach ($key in 'NEXT', 'PREV') {
        for ($i = 0; $i -lt $Turns; $i++) {
            Measure-Turn $key
            Start-Sleep -Milliseconds $PauseMs
        }
    }
} finally {
    $serial.Dispose()
}

$results | Format-Table -AutoSize -Wrap
if ($results) {
    foreach ($name in 'DeviceMs', 'TotalMs') {
        $sorted = @($results.$name | Sort-Object)
        $middle = ($sorted[[math]::Floor(($sorted.Count - 1) / 2)] + $sorted[[math]::Floor($sorted.Count / 2)]) / 2
        '{0}: median {1} ms, slowest {2} ms ({3} turns)' -f $name, $middle, $sorted[-1], $sorted.Count
    }
}
