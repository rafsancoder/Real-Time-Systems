# Testing report – Quiz Buzzer System

## Test environment

| Item | Value |
|---|---|
| Platform | **Wokwi simulator** (wokwi.com), ESP32-S3-DevKitC-1 model, simulation speed ≈ 99 % |
| Firmware | `firmware/quiz_buzzer/quiz_buzzer.ino` (identical to `wokwi/sketch.ino`) |
| Circuit | `wokwi/diagram.json`; button bouncing **enabled** (Wokwi default) |
| Date | 3 December 2026 |
| Evidence | full Serial log of the test run: [`../wokwi/serial_log_test_run.txt`](../wokwi/serial_log_test_run.txt); screenshots in [`../screenshots/`](../screenshots/) |
| Physical hardware | **not tested** – no physical board was used |

### How the buttons were pressed

Clicking a Wokwi button with the mouse produced a press that was too short for the 5 ms debouncer,
so nothing happened (the debouncer worked as designed). For repeatable tests, the
`wokwi-pushbutton` elements were pressed from the browser console. The script sent `mousedown`,
waited (normally 150–200 ms) and sent `mouseup`. Pressing two buttons "at the same time" means
two `mousedown` events in the same JavaScript step. The time between the browser and the
simulated time is not exact (a few ms), so the delays in the table are approximate browser times,
not simulator times.

All results below come from **one continuous simulation run** (boot to 110.6 s of simulated
time), except where marked.

## Results

| # | Test | Steps | Expected | Observed (log time) | Result |
|---|---|---|---|---|---|
| 1 | Initialization | Start simulation | Tasks created, OLED "READY", help printed | 296 ms: task list with priorities; timer service p1; OLED READY (screenshot 01) | PASS |
| 2 | Start of round | Press START | Round 1 opens, beep, countdown from 10 s | 32141 ms `START round 1`; OLED "GO! 9s" (screenshot 02) | PASS |
| 3 | Valid response | P2 pressed 2.8 s after START | P2 wins, green LED + melody, score P2 = 1 | 34991 ms `WINNER round 1: P2 … decision 130 us`; LED P2 on, buzzer note shown (screenshot 03) | PASS |
| 4 | First-response detection | Round 2: P3, then P1 ≈ 80 ms later | P3 wins, P1 ignored | 41338 ms P3 winner; 41437 ms `Press P1 ignored` (screenshot 04) | PASS |
| 5 | Simultaneous responses | Round 3: P1 and P4 pressed in the same JS step | TIE, no point | 46505 ms `TIE round 3: P1+P4 confirmed in the same 1 ms scan, no point given`; both LEDs blink (screenshot 05) | PASS |
| 6 | Near-simultaneous (≈ 4 ms apart) | Round 4: P2, then P3 4 ms later (browser time) | a single winner, the other ignored | 50769 ms P3 declared, 50770 ms P2 ignored (1 ms later). Exactly one winner, but **not P2**, which was pressed first in the browser. | PASS for "one winner"; **order not reliable below ≈ 5 ms** – limitation |
| 7 | Repeated presses / late response | After round 4: P4 pressed 5× (40 ms each, 40 ms gaps) | each press ignored, no state change | 51438–51786 ms: 5 × `Press P4 ignored … (state WINNER)` | PASS |
| 8 | Debounce | All presses with Wokwi bouncing on | one event per press, no extra events | `ignored presses 11` = exactly the 11 ignored presses made in the test (early P1, 2 late, 1 late, 1 late, 5 repeated, 1 after reset); every winner press gave one WINNER line | PASS |
| 9 | Early press | P1 before START (twice: 31572 ms, 69735 ms) | ignored, "press START first" | both logged as ignored in READY | PASS |
| 10 | Timeout | Round 5: no press for 10 s; also START pressed during the round | TIME UP, LEDs blink, START ignored | 54521 ms `START ignored: round 5 is running`; 62380 ms `TIMEOUT round 5 … (timer measured 9999.399 ms)` (screenshot 06) | PASS |
| 11 | Reset during a round | Round 6 started, RESET after ≈ 2.6 s | timers stopped, scores 0, READY | 68986 ms `RESET (round aborted): scores cleared`; no stale TIMEOUT later in the log; OLED READY, round 0 (screenshot 07) | PASS |
| 12 | Scores over multiple rounds | 20 automatic rounds, random player and delay (0.3–1.5 s) | scores equal the planned winners | planned P1 ×5, P2 ×5, P3 ×4, P4 ×6 → final `Scores: P1=5 P2=5 P3=4 P4=6` (screenshot 08) | PASS |
| 13 | Concurrent display updates | countdown ticks + winner events while the OLED needs ≈ 44 ms per frame | display always shows the latest state, controller never blocks | 74 frames drawn, OLED always matched the last log line in all screenshots; `feedbackQueue drops 0`; mailbox overwrite never fails by design | PASS |
| 14 | Queue overflow | console command `o`: 40 events sent without blocking by a producer at priority 6 | 16 accepted, 24 rejected, no blocking, game still works | 70667 ms `OVERFLOW TEST: burst 40 -> accepted 16, rejected (queue full) 24, queue now 0`; the next 20 rounds worked | PASS |
| 15 | Stability and resources | whole run (110 s simulated, 26 rounds), then `s` | no reset, no leak, stacks safe | no reboot; free heap 323332 B and min-ever 323332 B (no change); min free stack ≥ 2004 B for every task; 0 input/timer/feedback drops; 0 log mutex timeouts | PASS (short run) |

**Summary: 15 tests run, 14 passed completely, 1 (test 6) passed for its safety property, but showed
that the order of presses less than ≈ 5 ms apart is not reliably detected.**

### Not tested / limitations of the tests

| Item | Status |
|---|---|
| Grace rule: a press that starts just before the 10 s deadline and is confirmed after it (CLOSING state) | **Not tested** – a press could not be placed within a few ms of the deadline from the browser. The logic was reviewed only. |
| Priority inversion with the log mutex | Not provoked on purpose. Explained by design (priority inheritance); `log mutex timeouts 0` in the run. |
| Long-duration soak test (hours) | Not done. Only 110 s of simulated time. |
| Physical hardware (real button bounce, real I²C speed, real buzzer) | Not done. |
| Wokwi keyboard keys (1–4, S, R) | Defined in `diagram.json`; the synthetic keyboard events from the test script were not accepted by Wokwi, so the tests used the mouse events described above. |

## Measurements (from the statistics block at 110548 ms)

All values are **measured in the Wokwi simulation**. They are not physical hardware results.

| Quantity | Measured | Comment |
|---|---|---|
| InputTask scans | 110253 in 110.5 s | 1 ms period kept |
| InputTask period (max) | 1521 µs | nominal 1000 µs → max jitter ≈ 0.5 ms |
| InputTask execution time | avg 60 µs, max 96 µs | ≈ 6 % of core 1 (the simulated `digitalRead` is slow; real hardware is expected to be faster – estimate, not measured) |
| Confirm → decision | last 130 µs, max 147 µs | queue + controller |
| Press (first stable sample) → decision | last 4130 µs, max 4244 µs | includes ≈ 4 ms debounce |
| Press → winner LED on | last 5346 µs, max 5776 µs | |
| Press → OLED frame finished | last 49877 µs, max 75119 µs | the OLED frame alone: 44395–44956 µs |
| Answer timer | 9999399 µs (nominal 10000000) | −0.6 ms: tick quantization (expected −1…0 ms) |
| gameQueue maximum use | 16 / 16 | only during the overflow test |
| Dropped events (input / timer / feedback) | 0 / 0 / 0 | |
| Stack min free | Input 2176, Game 2004, Feedback 2004, Display 2236, loop 6076 B | of 3072 / 4096 / 3072 / 4096 / 8192 B |
| Free heap | 323332 B (min ever 323332 B) | no leak |

### Estimates (not measured)

- On a real ESP32-S3 at 240 MHz, a GPIO read takes much less than 1 µs, so InputTask should use well under
  1 % CPU. This is an estimate and must be checked on hardware.
- The I²C frame at 400 kHz needs about 1024 data bytes × 9 bits / 400 kHz ≈ 23 ms plus overhead. Wokwi
  measured ≈ 44 ms, so the simulated bus seems slower or the clock setting differs.

## Screenshots

| File | Shows |
|---|---|
| `01_ready_after_boot.jpg` | boot log, OLED READY |
| `02_round_open_countdown.jpg` | round 1 open, countdown 9 s |
| `03_winner_P2_led_buzzer.jpg` | P2 FIRST!, green LED on, buzzer active |
| `04_near_simultaneous_P3_wins.jpg` | P3 FIRST!, P1 ignored |
| `05_tie_P1_P4_same_scan.jpg` | TIE P1+P4, both LEDs |
| `06_timeout_time_up.jpg` | TIME UP, START ignored during round |
| `07_reset_mid_round_ready.jpg` | RESET during round 6 → READY, scores 0 |
| `08_20_rounds_statistics.jpg` | after 20 rounds: P4 FIRST!, statistics |
