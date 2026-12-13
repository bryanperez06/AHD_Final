<#
.SYNOPSIS
    Record the board's vibration CSV stream to a file (Person A, days 1-2).

.DESCRIPTION
    Reads "seconds,activity_mg,mark,state" lines from the ST-LINK virtual COM port,
    shows them live, and saves them to a CSV under data/. A "clock" column
    with the laptop's time is added so you can match the data to notes like
    "started washer 14:02". Lines starting with '#' (board comments) are shown
    but not saved. Stop with Ctrl+C; every line is written as it arrives, so
    nothing is lost.

    While no program has the port open, the ST-LINK holds some old output and
    drops the rest, then sends it all at once when the port opens. So the
    logger throws away everything that arrives in the first moment and starts
    from the next complete line. If seconds ever jump (a lost line), it shows
    a warning; the saved CSV just has that gap.

    No Python needed: this uses only Windows PowerShell.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tools\log_serial.ps1
    powershell -ExecutionPolicy Bypass -File tools\log_serial.ps1 -Name washer1_normal
    powershell -ExecutionPolicy Bypass -File tools\log_serial.ps1 -Port COM5
#>
param(
    [string]$Port,                 # e.g. COM3; found automatically if omitted
    [string]$Name = "cycle",       # file name prefix
    [int]$Baud = 115200
)

$ErrorActionPreference = 'Stop'

if (-not $Port) {
    $dev = Get-CimInstance Win32_PnPEntity |
        Where-Object { $_.Name -match 'STLink Virtual COM Port \((COM\d+)\)' } |
        Select-Object -First 1
    if (-not $dev) { throw "No ST-LINK COM port found. Is the board plugged in? Pass -Port COMx to choose one." }
    $Port = [regex]::Match($dev.Name, 'COM\d+').Value
}

$dataDir = Join-Path (Split-Path $PSScriptRoot -Parent) 'data'
New-Item -ItemType Directory -Force $dataDir | Out-Null
$file = Join-Path $dataDir ("{0}_{1}.csv" -f $Name, (Get-Date -Format 'yyyy-MM-dd_HHmm'))

$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
$sp.NewLine = "`n"
$sp.ReadTimeout = 2000
$writer = New-Object System.IO.StreamWriter($file, $false, (New-Object System.Text.UTF8Encoding $false))
$writer.AutoFlush = $true
$writer.WriteLine('seconds,activity_mg,mark,state,clock')

Write-Host "Logging $Port -> $file"
Write-Host "Press the board's blue button to mark events. Ctrl+C to stop."

$rows = 0
$lastSec = -1
try {
    $sp.Open()

    # Drop the stale burst the ST-LINK sends on open: keep discarding until the
    # port has been quiet for 300 ms (the board sends one line per second, so
    # a quiet gap means the burst is over), then wait for the next newline so
    # we start on a line boundary.
    $drained = 0
    $quietSince = Get-Date
    $deadline = (Get-Date).AddSeconds(3)
    while ((Get-Date) -lt $deadline) {
        $chunk = $sp.ReadExisting()
        if ($chunk) { $drained += $chunk.Length; $quietSince = Get-Date }
        elseif (((Get-Date) - $quietSince).TotalMilliseconds -ge 300) { break }
        Start-Sleep -Milliseconds 50
    }
    try { [void]$sp.ReadLine() } catch [System.TimeoutException] { }
    if ($drained) { Write-Host "Discarded $drained bytes of old buffered output" -ForegroundColor DarkGray }

    while ($true) {
        try { $line = $sp.ReadLine().Trim() } catch [System.TimeoutException] { continue }
        if (-not $line) { continue }
        if ($line.StartsWith('#') -or $line.StartsWith('seconds,')) {
            $color = if ($line -match ' -> ') { 'Cyan' } else { 'DarkGray' }   # state changes stand out
            Write-Host $line -ForegroundColor $color
            continue
        }
        if ($line -notmatch '^\d+,[\d.]+,[01](,[A-Z]+)?$') {
            Write-Host "skipped: $line" -ForegroundColor Yellow
            continue
        }
        $clock = Get-Date -Format 'HH:mm:ss'
        if ($line.Split(',').Count -eq 3) { $line += ',' }   # older firmware: no state column
        $writer.WriteLine("$line,$clock")
        $rows++
        $parts = $line.Split(',')
        $sec = [int]$parts[0]
        if ($lastSec -ge 0 -and $sec -ne $lastSec + 1) {
            if ($sec -lt $lastSec) { Write-Host "Board restarted (t went from $lastSec s to $sec s)" -ForegroundColor Yellow }
            else { Write-Host "Gap: $($sec - $lastSec - 1) line(s) lost between t=$lastSec s and t=$sec s" -ForegroundColor Yellow }
        }
        $lastSec = $sec
        $markText = if ($parts[2] -eq '1') { '  <-- MARK' } else { '' }
        Write-Host ("{0}  t={1,6}s  activity={2,8} mg  {3,-4}{4}" -f $clock, $parts[0], $parts[1], $parts[3], $markText)
    }
}
finally {
    if ($sp.IsOpen) { $sp.Close() }
    $writer.Close()
    Write-Host "Saved $rows rows to $file"
}
