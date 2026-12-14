# LaundryLink – Dorm Laundry Availability Monitor

A vibration sensor on a dorm washer that tells students whether it is **FREE**, **BUSY** or **DONE**, and notifies the person who claimed the load when it finishes.

- **Board:** STM32 B-L4S5I-IOT01A Discovery kit (STM32L4S5, Cortex-M4F at 120 MHz)
- **Sensor:** the on-board LSM6DSL accelerometer
- **Team:** Bryan Perez (Person A: sensing, state machine, claim button) and LaShae Clarke (Person B: Wi-Fi, status page, notifications, door sensor)

## Status

| Part | Owner | Status |
|---|---|---|
| Accelerometer sampling and activity value | A | ✅ Done, tested on hardware |
| CSV logging and plotting tools | A | ✅ Done |
| FREE / BUSY / DONE state machine, LED2 | A | ✅ Done, tested on a real washer cycle |
| Thresholds from real data | A | ✅ Done (one cycle; see [Limitations](#limitations)) |
| Claim button | A | ✅ Done, tested on hardware |
| Replay test (runs recorded CSVs through the real C code) | A | ✅ 19/19 checks pass |
| Wi-Fi connection (`wifi_app.c`) | B | ⬜ Not started; ST's driver is in `Drivers/WiFi/` |
| Status web page (`webpage.c`) | B | ⬜ Not started |
| Push notification (ntfy) | B | ⬜ Not started; call it when `laundry_notify_due()` returns 1 |
| Door sensor (`door.c`) | B | ⬜ Not started; call `laundry_door_opened()` |

## How it works

1. **Sampling.** TIM6 fires 50 times a second; each tick the main loop reads the accelerometer (set to 104 Hz, ±4 g) and computes the magnitude |a|.
2. **Activity.** Once a second, *activity* = standard deviation of |a| over that second, in mg. Gravity and board tilt cancel out; only shaking remains. A still board reads about 0.6 mg.
3. **State machine** ([Src/laundry.c](Src/laundry.c)), pure logic with no hardware calls so it also builds on a PC:

   | From | To | When |
   |---|---|---|
   | FREE or DONE | BUSY | at least **45 of the last 60 s** have activity ≥ **20 mg** |
   | BUSY | DONE (with door sensor) or FREE (without) | **300 s in a row** with activity < **2.5 mg** |
   | DONE | FREE | the door opens (`laundry_door_opened()`) |

   The "45 of 60" window lets the brief pauses between agitation strokes through; any movement above 2.5 mg restarts the 5-minute quiet count, so fill, soak and drain phases keep the machine BUSY.
4. **Claim button.** Pressing the blue USER button while BUSY claims the load. Only a claimed cycle raises `laundry_notify_due()` when it ends; the claim then clears for the next load. Presses while FREE or DONE are ignored. The button is debounced (30 ms).
5. **LED2.**

   | Pattern | Meaning |
   |---|---|
   | Off | FREE |
   | Solid | BUSY, unclaimed |
   | Solid with a short dark flick each second | BUSY, claimed |
   | 3 fast blinks | Claim accepted |
   | Blinking 1 Hz | DONE (door sensor builds only) |

### Interface for Person B ([Inc/laundry.h](Inc/laundry.h))

```c
machine_state_t laundry_get_state(void);       // MACHINE_FREE / BUSY / DONE
uint32_t laundry_get_elapsed_sec(void);        // "Busy – running 23 min"
uint32_t laundry_get_last_cycle_sec(void);
uint8_t  laundry_is_claimed(void);
uint8_t  laundry_notify_due(void);             // 1 once when a CLAIMED cycle ends -> send ntfy
uint8_t  laundry_cycle_just_finished(void);    // 1 once when ANY cycle ends (notify-everyone fallback)
void     laundry_door_opened(void);            // door.c: DONE -> FREE
```

The two "once" flags are independent: reading one does not clear the other. `main.c` reports state changes by comparing states, so it never consumes them.

## Getting started

### Tools

- **VS Code** with the **STM32Cube** extension. Opening the folder installs the toolchain pinned in `.settings/bundles.store.json` (GCC 15.3.1, CMake, Ninja).
- For the replay test only: **Visual Studio** with "Desktop development with C++" (the script uses its clang). Not needed to build the firmware.
- Python is not needed; the tools are PowerShell scripts.

### Build, flash, debug

| Action | In VS Code |
|---|---|
| Build | **Ctrl+Shift+B** |
| Build, flash and debug (stops at `main`) | **F5** |
| Flash and run with no debugger | Terminal → Run Task → **Flash and run (no debug)** |

Or from a terminal:

```powershell
cube cmake --build --preset Debug
```

### See the output

The board prints over the ST-LINK USB port ("STLink Virtual COM Port" in Device Manager, e.g. COM3) at **115200** baud, one line per second:

```
seconds,activity_mg,mark,state
136,221.08,0,BUSY
```

`mark` is 1 in the second the button was pressed. Lines starting with `#` are events, e.g. `# FREE -> BUSY at 136 s` or `# load claimed at 137 s`.

## Recording a cycle

Tape the board flat on the washer, plug it into the laptop with the **USB STLINK** port, and keep the laptop from sleeping. Then:

```powershell
powershell -ExecutionPolicy Bypass -File tools\log_serial.ps1 -Name washer1_normal
```

- Saves `data\washer1_normal_<date>_<time>.csv` with the laptop's clock time added to each line. Every line is written as it arrives; Ctrl+C loses nothing.
- Finds the COM port itself (`-Port COM5` to override), discards stale output buffered by the ST-LINK, and warns about gaps.
- Press the blue button at each phase change (fill, wash, drain, spin, stop) and note what each press meant.
- Keep it running at least 5 minutes after the washer stops, so the switch to FREE is recorded.

Plot it (PNG saved next to the CSV):

```powershell
powershell -ExecutionPolicy Bypass -File tools\plot_csv.ps1 data\washer1_normal_<date>.csv -On 20 -Off 2.5 -MaxY 55
```

Button presses show as red dashed lines; `-On`/`-Off` draw thresholds; `-MaxY` caps the y-axis so one spike doesn't flatten the plot.

## Testing

[tests/run_replay.ps1](tests/run_replay.ps1) compiles the real `laundry.c` for the PC and feeds it a CSV, one row per second, so thresholds can be checked without running another wash.

```powershell
# Self-test: 19 checks on a synthetic cycle and the real recorded cycle
powershell -ExecutionPolicy Bypass -File tests\run_replay.ps1

# Replay a recording, optionally with other thresholds
powershell -ExecutionPolicy Bypass -File tests\run_replay.ps1 -Csv data\<file>.csv -On 20 -Off 2.5
```

The self-test covers:

1. **No door sensor:** soak and drain don't end the cycle; BUSY within 1 min of the start; FREE about 5 min after the spin; one "finished" flag.
2. **Door sensor:** BUSY → DONE at the end, DONE → FREE when the door opens, flag fires on DONE only.
3. **Claim button:** claimed → 1 notification; unclaimed → 0; a press while FREE is ignored; with the door sensor the notification comes on DONE; the claim always clears at the end.
4. **Real cycle:** the 2026-12-13 recording, as recorded and with the accidental bump removed, gives exactly one BUSY, one FREE 5 min after the washer stopped, and one "done" flag.

## Results

### Washer cycle, 2026-12-13

One normal cycle on washer 1, 44.7 minutes recorded ([CSV](data/washer1_normal_2026-12-13.csv)):

![Washer cycle with proposed thresholds](data/washer1_normal_2026-12-13_proposed.png)

**Activity by phase:**

| Phase | Median | Range |
|---|---|---|
| Wash agitation | 37 mg | 24 lowest |
| Rinse agitation | 34 mg | 27 (10th percentile) |
| Final spin | 24 mg | 15 (10th percentile), one 201 mg spike in the first spin |
| Drain pump | 14 mg | 8.4–19 |
| **Rinse fill** (drum still, water running) | **5.6 mg** | **3.7–7.1** |
| **Washer stopped** | **0.6 mg** | **up to 1.0** |

**Button marks** (board seconds, laptop time):

| t (s) | Time | Event |
|---|---|---|
| 135 | 17:34:37 | Shortly after the washer started (wash agitation) |
| 789 | 17:45:28 | Draining (drum stopped at 747 s) |
| 876 | 17:46:55 | Stopped, then a different sound |
| 944 | 17:48:03 | Spinning |
| 992 | 17:48:50 | Spin stopped; rinse fill |
| 1037 | 17:49:35 | *(no press)* accidental bump, 37 mg spike |
| 1332 | 17:54:29 | Rinse agitation |
| 1571 | 17:58:27 | Draining |
| 1674 | 18:00:10 | Final spin |
| 1691 | 18:00:26 | Spin stopped briefly and restarted (spray rinse) |
| 2054 | 18:06:28 | Washer stopped |

**Timing:**

- The board switched to **FREE at 18:11:26**, **5 min 1 s** after the washer stopped (target: about 5 min). The extra second is the button press itself, which read 10 mg and restarted the count.
- **No false transitions** during the live run.
- **Time to BUSY: at most 68 s** after agitation started (target: about 1 min). The data starting at 6 s shows the washer filling (6–7 mg, FREE); the next row saved, 87 s, is already agitation and BUSY. Agitation started somewhere in the missing 19–86 s, so the exact time can't be measured, but BUSY came no later than 87 − 19 = 68 s after it.

### The rinse fill problem, and why the thresholds changed

The first thresholds were guesses: on 30 mg, off 10 mg. During the live run, the rinse fill sat at about 5.6 mg, **below the 10 mg off level, for 5 min 40 s**, longer than the 5-minute quiet limit. The board only stayed BUSY because an accidental bump at 17:49:35 restarted the count; it reached 4 min 52 s, 8 seconds short of a false FREE.

Replaying the cycle with that bump removed:

| | on 30, off 10 (old) | on 20, off 2.5 (new) |
|---|---|---|
| Cycle as recorded | ✅ correct | ✅ correct |
| Bump removed | ❌ False FREE at 17:53:50 mid-cycle, BUSY again 1.5 min later, **two** "done" flags | ✅ correct |

**Off = 2.5 mg** sits between a stopped washer (max 1.0 mg) and the rinse fill (min 3.7 mg), with more than 1 mg of margin each side. **On = 20 mg** stays well above the drain and fill and well below agitation. The 5-minute wait is unchanged, so FREE still comes 5 minutes after the real end.

Plot with the old thresholds: [washer1_normal_2026-12-13.png](data/washer1_normal_2026-12-13.png).

### Claim button test, 2026-12-13

Shaking the board by hand ([log](data/claim_test_2026-12-13_1832.csv)):

| Step | Result |
|---|---|
| Press while FREE | ✅ `claim ignored (machine is FREE)` at 92 s |
| Shake | ✅ BUSY at 136 s, after about 45 s of shaking |
| Press while BUSY | ✅ `load claimed at 137 s` |
| Still for 5 min | ✅ FREE at 440 s, exactly 300 s after the shaking stopped, with `claimed: notification due` |

## Limitations

- **One washer, one cycle.** Thresholds come from a single normal cycle. A different machine or setting could have a quieter fill. Replay every new recording with `tests\run_replay.ps1 -Csv ...` before trusting the values.
- **Cycle length is approximate.** The board assumes vibration began a full 60 s before BUSY; if it reached 45 of 60 sooner, the reported length is up to 15 s too long.
- **About 2 minutes are missing** from the start of the recording (19–86 s and 202–253 s), all during wash agitation: an ST-LINK buffering problem since fixed in the logger, and a minute lost while testing that fix. Replay treats the rows as consecutive, which shortens that phase slightly but does not affect the end-of-cycle checks.
- **The board must stay connected** to the laptop for logging. On a USB power bank it still detects cycles, but nothing is recorded.

## Repository layout

```
Src/, Inc/          firmware: main.c, vibration.c (sensor), laundry.c (state machine, claim)
Drivers/            ST HAL, CMSIS, board BSP, LSM6DSL driver, es_wifi (from STM32CubeL4)
tools/              log_serial.ps1 (record), plot_csv.ps1 (plot)
tests/              replay.c + run_replay.ps1 (PC replay test), synthetic cycle
data/               recorded cycles, plots, test logs
.vscode/            debug, build and flash configuration
cmake/              build files managed by the STM32Cube extension (don't edit)
```
