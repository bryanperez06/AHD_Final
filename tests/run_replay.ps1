<#
.SYNOPSIS
    Replay a cycle CSV through the real laundry.c on the PC, or run the
    built-in self-test.

.DESCRIPTION
    Compiles tests/replay.c + Src/laundry.c for Windows (Visual Studio's clang
    or MSVC, or any gcc/clang on PATH) and runs it.

    With no -Csv it runs the self-test on tests/data/synthetic_cycle.csv and
    checks the expected transitions, with and without the door sensor.
    It prints PASS/FAIL and exits 1 on failure.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tests\run_replay.ps1
    powershell -ExecutionPolicy Bypass -File tests\run_replay.ps1 -Csv data\washer1_normal_2026-12-14_1402.csv
    powershell -ExecutionPolicy Bypass -File tests\run_replay.ps1 -Csv data\washer1.csv -On 25 -Off 8
    powershell -ExecutionPolicy Bypass -File tests\run_replay.ps1 -Csv data\washer1.csv -Door -DoorOpenAfter 120
#>
param(
    [string]$Csv,
    [double]$On = 0,           # override LAUNDRY_ON_THRESHOLD (0 = use laundry.h)
    [double]$Off = 0,          # override LAUNDRY_OFF_THRESHOLD
    [switch]$Door,             # build with LAUNDRY_HAVE_DOOR_SENSOR=1
    [int]$DoorOpenAfter = -1   # with -Door: open the door N s after DONE
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$outDir = Join-Path $root 'build\host'
New-Item -ItemType Directory -Force $outDir | Out-Null

function Find-Compiler {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        foreach ($vs in (& $vswhere -products * -property installationPath)) {
            $clang = Join-Path $vs 'VC\Tools\Llvm\x64\bin\clang.exe'
            if (Test-Path $clang) { return @{ kind = 'clang'; exe = $clang } }
            $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path $vcvars) { return @{ kind = 'msvc'; exe = $vcvars } }
        }
    }
    foreach ($c in 'clang', 'gcc') {
        $cmd = Get-Command $c -ErrorAction SilentlyContinue
        if ($cmd) { return @{ kind = 'clang'; exe = $cmd.Source } }
    }
    throw "No PC C compiler found. Install Visual Studio (Desktop development with C++) or LLVM."
}

function Build-Replay([string[]]$defines, [string]$tag) {
    $exe = Join-Path $outDir "replay_$tag.exe"
    $srcs = @((Join-Path $root 'tests\replay.c'), (Join-Path $root 'Src\laundry.c'))
    $inc = Join-Path $root 'Inc'
    $cc = Find-Compiler
    if ($cc.kind -eq 'clang') {
        $args = @('-std=c11', '-Wall', '-Wextra', '-D_CRT_SECURE_NO_WARNINGS', "-I$inc") +
                ($defines | ForEach-Object { "-D$_" }) + $srcs + @('-o', $exe)
        & $cc.exe @args
    } else {
        $d = ($defines | ForEach-Object { "/D$_" }) -join ' '
        cmd /c "`"$($cc.exe)`" >nul && cl /nologo /W4 /D_CRT_SECURE_NO_WARNINGS /I`"$inc`" $d `"$($srcs[0])`" `"$($srcs[1])`" /Fe`"$exe`" /Fo`"$outDir\\`""
    }
    if ($LASTEXITCODE -ne 0) { throw "Build failed" }
    return $exe
}

function Format-Num([double]$v) { $v.ToString('0.0###', [Globalization.CultureInfo]::InvariantCulture) + 'f' }

function Invoke-Replay([string]$csvPath, [bool]$door, [int]$doorAfter, [string]$tag, [int]$claimAt = -1) {
    $defs = @()
    if ($On -gt 0) { $defs += "LAUNDRY_ON_THRESHOLD=$(Format-Num $On)" }
    if ($Off -gt 0) { $defs += "LAUNDRY_OFF_THRESHOLD=$(Format-Num $Off)" }
    if ($door) { $defs += 'LAUNDRY_HAVE_DOOR_SENSOR=1' }
    $exe = Build-Replay $defs $tag
    $a = @($csvPath)
    if ($door -and $doorAfter -ge 0) { $a += @('--door-open-after', "$doorAfter") }
    if ($claimAt -ge 0) { $a += @('--claim-at', "$claimAt") }
    $out = & $exe @a
    if ($LASTEXITCODE -ne 0) { throw "replay failed: $out" }
    return $out
}

function Show-Result($lines) {
    foreach ($l in $lines) {
        if ($l -match '^TRANSITION (\d+) (\w+) (\w+) (\d+)') {
            $msg = "{0,6} s ({1,5:0.0} min)  {2} -> {3}" -f $Matches[1], ([int]$Matches[1] / 60), $Matches[2], $Matches[3]
            if ($Matches[2] -eq 'BUSY') { $msg += "   cycle length $([math]::Round([int]$Matches[4] / 60, 1)) min" }
            Write-Host $msg
        } else {
            Write-Host $l -ForegroundColor DarkGray
        }
    }
}

function Get-Transitions($lines) {
    $lines | Where-Object { $_ -match '^TRANSITION' } | ForEach-Object {
        $p = $_.Split(' '); [pscustomobject]@{ t = [int]$p[1]; from = $p[2]; to = $p[3]; len = [int]$p[4] }
    }
}

# ---- replay a given file -----------------------------------------------------
if ($Csv) {
    $lines = Invoke-Replay (Resolve-Path $Csv).Path $Door.IsPresent $DoorOpenAfter 'custom'
    Show-Result $lines
    exit 0
}

# ---- self-test on the synthetic cycle ----------------------------------------
if ($On -gt 0 -or $Off -gt 0) { Write-Host "Self-test uses laundry.h thresholds; -On/-Off ignored." -ForegroundColor Yellow; $On = 0; $Off = 0 }
$syn = Join-Path $PSScriptRoot 'data\synthetic_cycle.csv'
if (-not (Test-Path $syn)) { & (Join-Path $PSScriptRoot 'make_synthetic_cycle.ps1') | Out-Null }

$fail = 0
function Test-That([bool]$cond, [string]$what) {
    if ($cond) { Write-Host "  PASS  $what" -ForegroundColor Green }
    else { Write-Host "  FAIL  $what" -ForegroundColor Red; $script:fail++ }
}
function Near([int]$v, [int]$want, [int]$tol) { [math]::Abs($v - $want) -le $tol }

Write-Host "Self-test 1: no door sensor (BUSY -> FREE)"
$lines = Invoke-Replay $syn $false -1 'selftest'
Show-Result $lines
$tr = @(Get-Transitions $lines)
Test-That ($tr.Count -eq 2) "exactly 2 transitions (soak and drain did not end the cycle)"
if ($tr.Count -ge 2) {
    Test-That ($tr[0].to -eq 'BUSY' -and $tr[0].t -gt 300 -and $tr[0].t -le 360) "BUSY within 1 min of the wash starting at 300 s (got $($tr[0].t) s)"
    Test-That ($tr[1].to -eq 'FREE' -and (Near $tr[1].t 2220 10)) "FREE about 5 min after the spin stops (got $($tr[1].t) s)"
    Test-That (Near $tr[1].len 1620 30) "cycle length about 27 min (got $([math]::Round($tr[1].len/60,1)) min)"
}
Test-That (($lines -match 'finished_flags=1').Count -eq 1) "cycle_just_finished fired exactly once"

Write-Host "`nSelf-test 2: door sensor (BUSY -> DONE, door opens 60 s later -> FREE)"
$lines = Invoke-Replay $syn $true 60 'selftest_door'
Show-Result $lines
$tr = @(Get-Transitions $lines)
Test-That ($tr.Count -eq 3) "exactly 3 transitions"
if ($tr.Count -ge 3) {
    Test-That ($tr[1].to -eq 'DONE' -and (Near $tr[1].t 2220 10)) "DONE when the cycle ends (got $($tr[1].t) s)"
    Test-That ($tr[2].to -eq 'FREE' -and $tr[2].t -eq $tr[1].t + 60) "FREE when the door opens (got $($tr[2].t) s)"
}
Test-That (($lines -match 'finished_flags=1').Count -eq 1) "notification flag fired once, on DONE (not on door open)"

Write-Host "`nSelf-test 3: claim button (synthetic cycle: BUSY ~346 s, ends ~2220 s)"
function Get-Summary($lines) { ($lines | Where-Object { $_ -match '^SUMMARY' }) }
$cases = @(
    @{ name = 'claimed while BUSY (row 1000)'; at = 1000; door = $false; claim = 'accepted'; notify = 1 },
    @{ name = 'never claimed'; at = -1; door = $false; claim = $null; notify = 0 },
    @{ name = 'press while FREE (row 100) is ignored'; at = 100; door = $false; claim = 'ignored'; notify = 0 },
    @{ name = 'claimed, door sensor: notify on DONE'; at = 1000; door = $true; claim = 'accepted'; notify = 1 }
)
foreach ($c in $cases) {
    $tag = if ($c.door) { 'selftest_door' } else { 'selftest' }
    $lines = Invoke-Replay $syn $c.door 60 $tag $c.at
    $sum = Get-Summary $lines
    $claimLine = $lines | Where-Object { $_ -match '^CLAIM' }
    $claimOk = if ($c.claim) { $claimLine -match $c.claim } else { -not $claimLine }
    Test-That ($claimOk -and $sum -match "notify_flags=$($c.notify) " -and $sum -match 'claimed_at_end=0' -and $sum -match 'finished_flags=1') "$($c.name): $($c.notify) notification(s), claim cleared at the end"
}

$real = Join-Path $root 'data\washer1_normal_2026-12-13.csv'
if (Test-Path $real) {
    Write-Host "`nSelf-test 4: real cycle (washer 1, 2026-12-13)"
    # The recording has an accidental bump at t=1037 s (17:49:35) that hid a
    # false FREE during the 5.7-min rinse fill. Test with and without it.
    $nobump = Join-Path $outDir 'washer1_nobump.csv'
    (Get-Content $real) -replace '^1037,37\.25,', '1037,5.60,' | Set-Content $nobump -Encoding ascii
    foreach ($case in @(@{ f = $real; name = 'as recorded' }, @{ f = $nobump; name = 'bump removed' })) {
        $lines = Invoke-Replay $case.f $false -1 'selftest_real'
        $tr = @(Get-Transitions $lines)
        $desc = ($tr | ForEach-Object { "$($_.from)->$($_.to)@$($_.t)" }) -join ', '
        Test-That ($tr.Count -eq 2 -and $tr[0].to -eq 'BUSY' -and $tr[1].to -eq 'FREE') "$($case.name): one BUSY, one FREE, no false FREE in the rinse fill ($desc)"
        # Row 2229 = t 2355 s: 5 min after the washer stopped (rows, not seconds:
        # the file is missing 120 s near the start).
        if ($tr.Count -ge 2) { Test-That (Near $tr[1].t 2229 5) "$($case.name): FREE 5 min after the washer stopped (row $($tr[1].t))" }
        Test-That (($lines -match 'finished_flags=1').Count -eq 1) "$($case.name): one 'done' notification"
        if ($case.name -eq 'as recorded' -and $tr.Count -ge 2) { $baseFree = $tr[1].t }
    }

    Write-Host "`nSelf-test 5: bump filter (bumps added to the real cycle after the washer stopped)"
    # The washer stopped at row ~1929; rows 2050.. are idle (~0.6 mg). A bump
    # of 1-2 s must not delay FREE; one lasting 3 s counts as movement.
    $base = Get-Content $real
    function New-Bumped([double[]]$values, [string]$name) {
        $out = $base.Clone()
        for ($i = 0; $i -lt $values.Count; $i++) {
            $p = $out[2050 + $i].Split(','); $p[1] = '{0:F2}' -f $values[$i]; $out[2050 + $i] = $p -join ','
        }
        $f = Join-Path $outDir "washer1_$name.csv"; $out | Set-Content $f -Encoding ascii; $f
    }
    $bumps = @(
        @{ name = '1 s bump (37 mg)'; v = @(37.25); same = $true },
        @{ name = '2 s bump (37, 80 mg)'; v = @(37.25, 80.0); same = $true },
        @{ name = '3 s bump (37, 80, 37 mg)'; v = @(37.25, 80.0, 37.25); same = $false }
    )
    foreach ($b in $bumps) {
        $f = New-Bumped $b.v ($b.name -replace '[^0-9a-z]', '')
        $tr = @(Get-Transitions (Invoke-Replay $f $false -1 'selftest_real'))
        $got = if ($tr.Count -ge 2) { $tr[1].t } else { -1 }
        if ($b.same) {
            Test-That ($tr.Count -eq 2 -and $got -eq $baseFree) "$($b.name) after the washer stopped is ignored: FREE at row $got, same as without it"
        } else {
            # Counts as movement: the 5-min count restarts once the bump is over (row 2055).
            Test-That ($tr.Count -eq 2 -and (Near $got 2354 3)) "$($b.name) counts as movement: FREE delayed to row $got (5 min after it)"
        }
    }
}

if ($fail) { Write-Host "`n$fail check(s) FAILED" -ForegroundColor Red; exit 1 }
Write-Host "`nAll checks passed" -ForegroundColor Green
