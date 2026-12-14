<#
.SYNOPSIS
    Generate tests/data/synthetic_cycle.csv: a made-up 40-minute wash used to
    check the state machine before real data exists.

.DESCRIPTION
    Phases (seconds), activity in mg. The levels are guesses, not measurements;
    the point is the shape: quiet phases inside the cycle that must NOT end it.

       0- 120  idle              ~1
     120- 300  fill (valve only) ~3   quiet, below OFF
     300- 900  wash agitation   ~60   with dips into the 10-30 band
     900-1140  soak (4 min)      ~2   quiet; shorter than 5 min, must stay BUSY
    1140-1500  rinse agitation  ~60
    1500-1620  drain            ~15   between OFF and ON
    1620-1920  spin            ~150
    1920-2400  idle (8 min)      ~1   cycle is over

    Expected with the laundry.h thresholds (on 20, off 2.5 mg; these levels
    predate the real recording and still pass): BUSY within 60 s of 300 s, cycle end at
    ~2220 s (1920 + 300), cycle length ~1620 s, and nothing else.
    Fixed random seed, so the file is the same every time.
#>
$rng = New-Object System.Random 42
function Get-Noise([double]$sd) {
    # Box-Muller normal noise
    $u1 = 1.0 - $rng.NextDouble(); $u2 = $rng.NextDouble()
    return $sd * [math]::Sqrt(-2.0 * [math]::Log($u1)) * [math]::Cos(2.0 * [math]::PI * $u2)
}

$phases = @(
    @{ end = 120;  mean = 1;   sd = 0.3 },
    @{ end = 300;  mean = 3;   sd = 1 },
    @{ end = 900;  mean = 60;  sd = 20 },
    @{ end = 1140; mean = 2;   sd = 0.8 },
    @{ end = 1500; mean = 60;  sd = 20 },
    @{ end = 1620; mean = 15;  sd = 3 },
    @{ end = 1920; mean = 150; sd = 30 },
    @{ end = 2400; mean = 1;   sd = 0.3 }
)

$out = New-Object System.Text.StringBuilder
[void]$out.AppendLine('seconds,activity_mg,mark,state,clock')
$p = 0
for ($t = 1; $t -le 2400; $t++) {
    while ($t -gt $phases[$p].end) { $p++ }
    $v = [math]::Max(0.2, $phases[$p].mean + (Get-Noise $phases[$p].sd))
    $mark = if (@(121, 301, 901, 1141, 1501, 1621, 1921) -contains $t) { 1 } else { 0 }
    [void]$out.AppendLine(('{0},{1},{2},,' -f $t, $v.ToString('0.00', [Globalization.CultureInfo]::InvariantCulture), $mark))
}

$dir = Join-Path $PSScriptRoot 'data'
New-Item -ItemType Directory -Force $dir | Out-Null
$file = Join-Path $dir 'synthetic_cycle.csv'
[IO.File]::WriteAllText($file, $out.ToString(), (New-Object System.Text.UTF8Encoding $false))
Write-Host "Wrote $file"
