# Quiz Buzzer System – ESP32-S3 + FreeRTOS

**Real-Time Systems (EFS8050-3005), Savonia 2026 – Final Engineering Project**
Approved project idea **#10 "Quiz Buzzer System"** from the course project list.

![Winner detected: P2 FIRST!, green LED and buzzer](screenshots/03_winner_P2_led_buzzer.jpg)

---

## 1. Author

| Member | GitHub | Role |
|---|---|---|
| (one-person project) | [rafsancoder](https://github.com/rafsancoder) | everything: design, firmware, circuit, testing, documentation, presentation |

The brief allows teams of 2–3 students. This project was done **alone** (see section 25).

## 2. Summary

A quiz buzzer for four teams. The teacher presses **START** to open a 10-second answer window.
The first team to press its button wins the round: its LED lights, the buzzer plays a short melody
and the OLED shows the winner and the scores. All later presses are ignored until the next round.
If nobody answers in time, the round ends with **TIME UP**. Presses within the same 1 ms scan are
declared a **TIE**. **RESET** clears the game at any time.

The system is built from four FreeRTOS tasks with clear responsibilities. They communicate
through queues and use two software timers and a mutex.

## 3. Requirements coverage (Moodle brief)

| Requirement | Where |
|---|---|
| At least 3 FreeRTOS tasks with clear responsibilities | 4 tasks – [section 10](#10-freertos-tasks) |
| A queue for events between tasks | `gameQueue`, `feedbackQueue`, `displayQueue` – [section 12](#12-queues-and-messages) |
| At least two priorities, explained | priorities 5 / 4 / 3 / 2 (+1) – [section 11](#11-priorities) |
| FreeRTOS timing functions | `vTaskDelayUntil` (1 ms sampling), `vTaskDelay`, software timers – [section 14](#14-timing-and-timers) |
| Mutex for a shared resource | `logMutex` around the shared UART – [section 13](#13-shared-resources-and-mutex) |
| No `delay()` for main timing | only one `delay(200)` in `setup()` before the RTOS work starts |
| Correct response to user input | first-press detection, ignored late presses – [section 19](#19-test-summary) |
| Important situation: reset / timeout / wrong input | reset mid-round, timeout, early press, tie – all tested |
| Useful tasks, no extra tasks | one task per independent activity – [section 10](#10-freertos-tasks) |
| Simple task diagram | [section 9](#9-architecture) and [`diagrams/`](diagrams/) |
| Hardware description + operating instructions | [section 6](#6-hardware), [section 17](#17-operating-instructions), [`docs/hardware-design.md`](docs/hardware-design.md) |
| Brief FreeRTOS explanation | sections 10–15, [`docs/freertos-architecture.md`](docs/freertos-architecture.md) |
| Presentation | [`presentation/`](presentation/) (PPTX and PDF) |

## 4. Features

- 4 player buttons, START and RESET buttons, 4 player LEDs, buzzer, 128 × 64 OLED
- 1 ms input sampling with 5 ms debouncing and microsecond time stamps
- First-press detection; same-scan presses → TIE (no point)
- 10 s answer window with a live countdown; timeout handling with a grace period for presses still being debounced
- Scores and round numbers over many rounds; RESET at any time, also during a round
- Feedback patterns that stop at once when a new command arrives
- Built-in measurements: latency, timer accuracy, queue use, stack high-water marks, heap
- Serial console: `s` statistics, `o` queue overflow test, `h` help

## 5. Repository structure (this folder)

```
Final-Project/
├── README.md                     this report
├── firmware/quiz_buzzer/quiz_buzzer.ino   source code (Arduino-ESP32 3.x)
├── wokwi/
│   ├── sketch.ino                same code as firmware/ (used in Wokwi)
│   ├── diagram.json              Wokwi circuit
│   ├── libraries.txt             Adafruit SSD1306, Adafruit GFX Library
│   └── serial_log_test_run.txt   full Serial output of the test run
├── docs/
│   ├── hardware-design.md        BOM, pin table, electrical notes, operating instructions
│   ├── freertos-architecture.md  tasks, priorities, queues, mutex, timers, RT issues
│   ├── testing-report.md         15 tests, measurements, limitations
│   └── demonstration-guide.md    demo script + 20 likely questions with answers
├── diagrams/                     6 Mermaid diagrams (rendered by GitHub)
├── screenshots/                  8 screenshots from the Wokwi test run
└── presentation/                 slides (PPTX + PDF, with speaker notes)
```

## 6. Hardware

| Part | Qty |
|---|---|
| ESP32-S3-DevKitC-1 | 1 |
| SSD1306 OLED 128 × 64, I²C (0x3C) | 1 |
| Push buttons (P1–P4, START, RESET) | 6 |
| LEDs red / green / blue / yellow + 220 Ω resistors | 4 + 4 |
| Passive buzzer | 1 |

Full bill of materials and electrical notes: [`docs/hardware-design.md`](docs/hardware-design.md).

## 7. Pin table

| Signal | GPIO | | Signal | GPIO |
|---|---|---|---|---|
| P1 button | 4 | | LED P1 (red) | 10 |
| P2 button | 5 | | LED P2 (green) | 11 |
| P3 button | 6 | | LED P3 (blue) | 12 |
| P4 button | 7 | | LED P4 (yellow) | 13 |
| START button | 15 | | Buzzer | 14 |
| RESET button | 16 | | OLED SDA / SCL | 8 / 9 |

Buttons: GPIO → button → GND, internal pull-up, pressed = LOW.

## 8. Simulation (Wokwi)

**Wokwi project (public):** <https://wokwi.com/projects/482421439578728449>
Open the link and press the green start button; no account is needed. The saved `sketch.ino` and
`diagram.json` are identical to the files in [`wokwi/`](wokwi/) (checked by SHA-256 after saving).
Wokwi rewrote `libraries.txt` with its own header lines; the libraries are the same.

The circuit and code are also in [`wokwi/`](wokwi/). To recreate the project yourself:

1. Open a new ESP32-S3 project on [wokwi.com](https://wokwi.com/projects/new/esp32-s3).
2. Replace `sketch.ino` and `diagram.json` with the files from `wokwi/`.
3. In the Library Manager add **Adafruit SSD1306** and **Adafruit GFX Library**.
4. Start the simulation. Hold each button for about ¼ s (very short clicks are filtered by the debouncer).

Note: the Wokwi project is public (the free plan has no unlisted option), so its code can be seen
by anyone with the link, even though this repository is private. It contains no credentials.

## 9. Architecture

```mermaid
flowchart LR
    BTN[6 buttons] --> IN["InputTask p5<br/>1 ms scan + debounce"]
    IN -- gameQueue --> GC["GameControllerTask p4<br/>state machine, scores"]
    TM["Software timers<br/>10 s timeout, 1 s tick"] -- gameQueue --> GC
    GC -- feedbackQueue --> FB["FeedbackTask p3"] --> OUT1[LEDs + buzzer]
    GC -- "displayQueue (mailbox)" --> DS["DisplayTask p2"] --> OUT2[OLED]
    GC & DS & CON["loop console p1"] -. logMutex .-> UART[Serial0]
```

More diagrams: [system architecture](diagrams/01-system-architecture.md) ·
[hardware block](diagrams/02-hardware-block.md) · [task communication](diagrams/03-task-communication.md) ·
[queue/timer interaction](diagrams/04-queue-timer-interaction.md) · [state machine](diagrams/05-state-machine.md) ·
[timing sequence](diagrams/06-timing-sequence.md)

## 10. FreeRTOS tasks

| Task | Prio | Trigger | Responsibility | Owns |
|---|---|---|---|---|
| InputTask | 5 | every 1 ms (`vTaskDelayUntil`) | sample + debounce 6 buttons, time-stamp presses, send events | button GPIOs |
| GameControllerTask | 4 | `gameQueue` | state machine, first-press decision, scores, timers | game state |
| FeedbackTask | 3 | `feedbackQueue` | LED and buzzer patterns | LEDs, buzzer |
| DisplayTask | 2 | `displayQueue` | draw the OLED from a snapshot | OLED, I²C |
| loop() console | 1 | every 50 ms | statistics, overflow test | – |

All application tasks are pinned to core 1, so the priorities define which task runs first.
Every task is needed: merging any two would let a slow job (melody, 44 ms OLED frame) block
input or decisions.

## 11. Priorities

InputTask is highest because its time stamps decide who was first and it must keep a steady
1 ms period. Its work is short (≈ 60 µs measured in Wokwi). The controller comes next, so a
decision is never delayed by output work. LEDs/buzzer (fast, the main signal) come before the
OLED (slow, ≈ 44 ms per frame, a short delay is not noticeable). Details:
[`docs/freertos-architecture.md` §3](docs/freertos-architecture.md#3-priority-justification).

## 12. Queues and messages

| Queue | Size | From → to | When full |
|---|---|---|---|
| `gameQueue` | 16 × `GameEvent` (type, player mask, round, press time, confirm time) | InputTask, timer callbacks → controller | sender does not wait; event dropped and counted |
| `feedbackQueue` | 8 × `FeedbackCmd` | controller → FeedbackTask | dropped and counted |
| `displayQueue` | 1 × `DisplayState` (mailbox) | controller → DisplayTask | `xQueueOverwrite` – only the newest state is kept |

One consumer reads all game events, so button presses, ticks and timeouts are handled
**one at a time, in order**. There is no race on the game state.

## 13. Shared resources and mutex

Each hardware resource has **one owner task**, so the game state, the OLED and the LEDs need no lock.
The one resource that several tasks really share is the **UART (`Serial0`)**: the controller,
the display and the console all write log lines. `logMutex` makes sure lines are not mixed. The
text is formatted first, and the mutex is held only while writing. FreeRTOS mutexes use priority
inheritance, which limits priority inversion. InputTask never takes the mutex.

## 14. Timing and timers

- `vTaskDelayUntil` – 1 ms fixed-rate sampling (measured max period 1521 µs)
- `roundTimer` – one-shot software timer, 10 s answer window (measured 9999.399 ms)
- `tickTimer` – auto-reload 1 s, countdown on the OLED
- timer callbacks only post an event; the round number is stored in the timer ID so that stale events are ignored
- `xQueuePeek` with a timeout as the step delay of LED/buzzer patterns, so a new command interrupts a pattern
- `esp_timer_get_time()` (µs) for the time stamps and latency measurements

## 15. Game logic and the simultaneous-press rule

States: READY → OPEN → WINNER / TIE / CLOSING → TIMEOUT, and START / RESET
([state diagram](diagrams/05-state-machine.md)).

**Who is first:** all player buttons are sampled in the same 1 ms scan. A press that is confirmed
in an earlier scan wins. Presses confirmed in **the same scan** cannot be ordered, so the
result is a **TIE** (both LEDs blink, no point, the teacher asks again). We think this is fairer than a
fixed or random tie-break. In the test, presses ≈ 4 ms apart were not always ordered correctly
(contact bounce, input timing), so the real precision is "a few milliseconds". This is well below
human reaction-time differences.

**Deadline:** a press that starts before the 10 s deadline but finishes debouncing just after it
still counts (10 ms CLOSING grace period).

## 16. Building the firmware

- Arduino IDE 2.x, board package **esp32 by Espressif 3.x**, board *ESP32S3 Dev Module*
- Libraries: Adafruit SSD1306, Adafruit GFX Library
- Open `firmware/quiz_buzzer/quiz_buzzer.ino`, upload, Serial Monitor 115200 baud (UART port)

## 17. Operating instructions

1. Power on → OLED **READY**.
2. Teacher reads a question and presses **START** → beep, **GO!** and a 10 s countdown.
3. First team to press → its LED, a melody, **Px FIRST!**, +1 point. Later presses are ignored.
4. Same 1 ms scan → **TIE**, no point. No press in 10 s → **TIME UP**.
5. **START** = next round, **RESET** = stop the round and clear all scores.
6. Serial Monitor: `s` statistics, `o` queue overflow test, `h` help.

## 18. Test plan

15 tests: initialization, start, valid response, first-response detection, simultaneous and
near-simultaneous presses, repeated/late presses, debounce, early press, timeout, reset during a
round, scores over 20 rounds, concurrent display updates, queue overflow, stability/resources.
Full table: [`docs/testing-report.md`](docs/testing-report.md).

## 19. Test summary

All tests were run in the **Wokwi simulator** (one continuous run, log:
[`wokwi/serial_log_test_run.txt`](wokwi/serial_log_test_run.txt)).

| Result | Tests |
|---|---|
| PASS | 1–5, 7–15 (14 tests) |
| PASS with limitation | 6 – presses ≈ 4 ms apart: exactly one winner, but not the one pressed first in the browser |
| Not tested | CLOSING grace rule (a press could not be timed within ms of the deadline), physical hardware, long soak test |

| Screenshot | |
|---|---|
| ![ready](screenshots/01_ready_after_boot.jpg) | ![countdown](screenshots/02_round_open_countdown.jpg) |
| READY after boot | round open, countdown |
| ![tie](screenshots/05_tie_P1_P4_same_scan.jpg) | ![timeout](screenshots/06_timeout_time_up.jpg) |
| TIE P1+P4 (same scan) | TIME UP after 10 s |

## 20. Measured results (Wokwi simulation)

| Quantity | Value |
|---|---|
| Press confirmed → winner decided | 130–147 µs |
| Press (first stable sample) → decision | 4.1–4.2 ms (includes the 5-sample debounce) |
| Press → winner LED on | 5.3–5.8 ms |
| Press → OLED updated | 50–75 ms (one frame ≈ 44 ms) |
| 10 s timer | 9999.399 ms |
| InputTask period / execution | max 1521 µs / avg 60 µs (≈ 6 % of core 1 in the simulator) |
| Queue overflow test | 40 sent → 16 accepted, 24 rejected, no blocking |
| Minimum free stack | Input 2176 B, Game 2004 B, Feedback 2004 B, Display 2236 B |
| Free heap | 323332 B before and after – no leak |

These are **simulation** results, not measurements on a physical board. No hard real-time
guarantee is claimed.

## 21. Real-time problems considered

Race conditions (single owner + snapshots), timer/stop races (round number in the timer ID),
deadlock (one mutex, never nested, no blocking sends), priority inversion (mutex priority
inheritance, InputTask never logs), queue overflow (timeout 0 + counters, tested), stack (high-water
marks measured), debouncing (5 ms, tested with Wokwi bounce), CPU use (measured), simultaneous
events (one serialized queue, TIE rule, deadline grace) and reset during a round (tested).
Table: [`docs/freertos-architecture.md` §7](docs/freertos-architecture.md#7-real-time-issues-and-how-they-are-handled).

## 22. Limitations

- Tested only in Wokwi. Real button bounce, I²C speed and buzzer behaviour were not checked on hardware.
- First-press resolution is 1 ms plus up to ~5 ms of debounce/bounce effect; presses closer than this may be ordered wrongly (test 6).
- The CLOSING grace rule is implemented but not tested.
- The score counts first responses; correctness of the spoken answer is judged by the teacher and is not entered into the system.
- The software timer has 1 ms resolution (measured −0.6 ms on 10 s).

## 23. Future improvements

- Test on a physical ESP32-S3 and compare the latency numbers
- GPIO interrupts with hardware time stamps for sub-millisecond ordering
- "Wrong answer" button: give the turn to the next team
- Long soak test and run-time statistics (`vTaskGetRunTimeStats`)

## 24. Demonstration

Demo script and 20 likely questions with answers: [`docs/demonstration-guide.md`](docs/demonstration-guide.md).
Slides: [`presentation/`](presentation/).

## 25. Individual contribution and use of AI

This is a **one-person project**. I (rafsancoder) chose the approved project idea, and I am responsible for the
design decisions, firmware, Wokwi circuit, tests, documentation and presentation.
The project is **not registered** in the course group spreadsheet (`RTOS_Groups_26.xlsx`) yet. The
spreadsheet was not edited.

**AI assistance:** I used an AI assistant (Claude) to help write the firmware and documentation, to
run the tests in the Wokwi simulator and to prepare the diagrams and slides. All results in this report
come from the real simulation run. The serial log and screenshots are unedited outputs (the log
file was checked against the simulator output with a SHA-256 hash). Nothing was tested on physical
hardware, and this is stated wherever results are shown.

## 26. References

- Course material: Real-Time Systems, Savonia 2026 (lectures and labs 4–9 in this repository)
- FreeRTOS documentation: tasks, queues, semaphores/mutexes, software timers – https://www.freertos.org/Documentation
- Espressif ESP-IDF FreeRTOS (SMP) guide – https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/system/freertos.html
- Arduino-ESP32 core 3.x documentation (LEDC, GPIO) – https://docs.espressif.com/projects/arduino-esp32/
- ESP32-S3-DevKitC-1 user guide (pin layout) – Espressif
- Adafruit SSD1306 and Adafruit GFX libraries – https://github.com/adafruit
- Wokwi simulator documentation (ESP32-S3, pushbutton, buzzer) – https://docs.wokwi.com
