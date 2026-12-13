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
try {
    $sp.Open()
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
        $markText = if ($parts[2] -eq '1') { '  <-- MARK' } else { '' }
        Write-Host ("{0}  t={1,6}s  activity={2,8} mg  {3,-4}{4}" -f $clock, $parts[0], $parts[1], $parts[3], $markText)
    }
}
finally {
    if ($sp.IsOpen) { $sp.Close() }
    $writer.Close()
    Write-Host "Saved $rows rows to $file"
}
