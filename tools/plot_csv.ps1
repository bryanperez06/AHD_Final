<#
.SYNOPSIS
    Plot a logged cycle (activity vs. time) to a PNG next to the CSV.

.DESCRIPTION
    Draws activity_mg against minutes, with button marks as red dashed
    vertical lines. Pass -On / -Off to draw candidate thresholds for the
    busy/free state machine (days 3-5). Uses the charting library built into
    Windows (.NET Framework), so nothing needs installing.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tools\plot_csv.ps1 data\cycle_2026-12-13_1402.csv
    powershell -ExecutionPolicy Bypass -File tools\plot_csv.ps1 data\washer1.csv -On 40 -Off 15
#>
param(
    [Parameter(Mandatory = $true)][string]$Csv,
    [double]$On = 0,      # "clearly running" threshold to draw (0 = none)
    [double]$Off = 0,     # "clearly still" threshold to draw (0 = none)
    [double]$MaxY = 0,    # cap the y-axis (e.g. 60) so one big spike doesn't squash the rest
    [string]$Title,
    [string]$Out          # PNG path (default: next to the CSV)
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Windows.Forms.DataVisualization
Add-Type -AssemblyName System.Drawing
$DV = 'System.Windows.Forms.DataVisualization.Charting'

$Csv = (Resolve-Path $Csv).Path
$rows = Import-Csv $Csv
if ($rows.Count -eq 0) { throw "No data rows in $Csv" }
if (-not $Title) { $Title = [IO.Path]::GetFileNameWithoutExtension($Csv) }

$chart = New-Object "$DV.Chart"
$chart.Width = 1400; $chart.Height = 600
$chart.BackColor = [Drawing.Color]::White
$chart.Titles.Add($Title) | Out-Null
$chart.Titles[0].Font = New-Object Drawing.Font('Segoe UI', 14, [Drawing.FontStyle]::Bold)

$area = New-Object "$DV.ChartArea" 'main'
$area.AxisX.Title = 'Time (minutes)'
$area.AxisY.Title = 'Activity (mg, std dev of |a| per second)'
$area.AxisX.MajorGrid.LineColor = [Drawing.Color]::Gainsboro
$area.AxisY.MajorGrid.LineColor = [Drawing.Color]::Gainsboro
$area.AxisX.Minimum = 0
$area.AxisX.LabelStyle.Format = '0.##'
$chart.ChartAreas.Add($area)

$s = New-Object "$DV.Series" 'activity'
$s.ChartType = [System.Windows.Forms.DataVisualization.Charting.SeriesChartType]::FastLine
$s.Color = [Drawing.Color]::FromArgb(31, 119, 180)
$s.BorderWidth = 1
$chart.Series.Add($s)

$peak = 0.0
foreach ($r in $rows) {
    $t = [double]$r.seconds / 60.0
    $y = [double]$r.activity_mg
    if ($y -gt $peak) { $peak = $y }
    $s.Points.AddXY($t, $y) | Out-Null
    if ($r.mark -eq '1') {
        $line = New-Object "$DV.VerticalLineAnnotation"
        $line.AxisX = $area.AxisX; $line.AxisY = $area.AxisY
        $line.X = $t; $line.IsInfinitive = $true; $line.ClipToChartArea = 'main'
        $line.LineColor = [Drawing.Color]::Crimson
        $line.LineDashStyle = [System.Windows.Forms.DataVisualization.Charting.ChartDashStyle]::Dash
        $chart.Annotations.Add($line)
    }
}

foreach ($th in @(@{ v = $On; name = 'on'; c = [Drawing.Color]::DarkOrange },
                  @{ v = $Off; name = 'off'; c = [Drawing.Color]::SeaGreen })) {
    if ($th.v -gt 0) {
        $strip = New-Object "$DV.StripLine"
        $strip.IntervalOffset = $th.v; $strip.StripWidth = 0
        $strip.BorderColor = $th.c; $strip.BorderWidth = 2
        $strip.BorderDashStyle = [System.Windows.Forms.DataVisualization.Charting.ChartDashStyle]::Dash
        $strip.Text = "$($th.name) = $($th.v) mg"; $strip.ForeColor = $th.c
        $area.AxisY.StripLines.Add($strip)
    }
}

# Make sure threshold lines are inside the plotted range.
$top = [math]::Max($peak, [math]::Max($On, $Off))
if ($MaxY -gt 0) { $area.AxisY.Maximum = $MaxY }
elseif ($top -gt 0) { $area.AxisY.Maximum = [math]::Ceiling($top * 1.1) }
$area.AxisY.Minimum = 0

$png = if ($Out) { $Out } else { [IO.Path]::ChangeExtension($Csv, '.png') }
$chart.SaveImage($png, 'Png')
$mins = [math]::Round(([double]$rows[-1].seconds) / 60.0, 1)
Write-Host "Saved $png  ($($rows.Count) points, $mins min, peak $([math]::Round($peak,1)) mg)"
