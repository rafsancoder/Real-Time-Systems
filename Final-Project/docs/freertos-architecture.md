# FreeRTOS architecture – Quiz Buzzer System

Source: [`../firmware/quiz_buzzer/quiz_buzzer.ino`](../firmware/quiz_buzzer/quiz_buzzer.ino)
(ESP32-S3, Arduino-ESP32 core 3.x, FreeRTOS of ESP-IDF 5, tick rate 1000 Hz).

## 1. Design idea: one owner per resource

The main rule of the design is **resource ownership**: every resource is changed by only one
task. Other tasks never touch it directly. They send a message to the owner through a queue.

| Resource | Owner | How others use it |
|---|---|---|
| Button GPIOs (inputs) | InputTask | – (only InputTask reads them) |
| Game state: state, round, scores, winner, deadline | GameControllerTask | send `GameEvent` to `gameQueue` |
| LEDs and buzzer (LEDC) | FeedbackTask | GameController sends `FeedbackCmd` |
| OLED and the I²C bus (`Wire`, `display`) | DisplayTask | GameController sends a `DisplayState` snapshot |
| UART `Serial0` (log output) | **shared** | protected by `logMutex` |
| Statistics counters | one writer task per field | console only reads 32-bit values |

Because of this, the game state needs **no mutex at all**: it is never shared. The OLED also
needs no mutex, because only DisplayTask draws. The UART is the one resource that several
tasks really share (they all write log lines), so it is protected by a mutex. The Moodle brief
mentions the display as a typical shared resource. Here the display was made single-owner on
purpose, and the mutex protects the shared UART instead.

## 2. Task specification

| Task | Priority | Stack | Period / trigger | Responsibility | Blocks on | Measured (Wokwi) |
|---|---|---|---|---|---|---|
| InputTask | 5 | 3072 B | periodic 1 ms, `vTaskDelayUntil` | sample 6 buttons, debounce, time-stamp, send events | `vTaskDelayUntil` | exec avg 60 µs, max 96 µs; period max 1521 µs; min free stack 2176 B |
| GameControllerTask | 4 | 4096 B | event-driven | state machine, first-press decision, scores, timers | `xQueueReceive(gameQueue)` | decision 130–147 µs after confirm; min free stack 2004 B |
| FeedbackTask | 3 | 3072 B | event-driven | LED and buzzer patterns | `xQueueReceive` / `xQueuePeek` (pattern steps) | LED on 5.3–5.8 ms after press start; min free stack 2004 B |
| DisplayTask | 2 | 4096 B | event-driven | draw the OLED from a snapshot | `xQueueReceive(displayQueue)` | frame 44–45 ms; min free stack 2236 B |
| loop() (Arduino loopTask) | 1 | 8192 B (core default) | every 50 ms (`vTaskDelay`) | serial console: statistics, overflow test | `vTaskDelay` | min free stack 6076 B |
| Timer service (FreeRTOS) | 1 (system) | system | on timer expiry | runs `roundTimer` / `tickTimer` callbacks | – | reported by the firmware at boot: priority 1, no core affinity |

All four application tasks are created with `xTaskCreatePinnedToCore(..., core 1)`. On a
dual-core ESP32-S3 two tasks can otherwise run **at the same time** on both cores, and then
"higher priority runs first" is no longer true between them. Pinning all of them to core 1
(the Arduino application core) makes the priority order easy to reason about and to explain.
The Wi-Fi/system tasks stay on core 0.

Only the needed tasks exist: one per independent activity (sampling, deciding, signalling,
drawing). Merging Feedback into the controller would make the controller wait during melodies.
Merging Display into the controller would block decisions for ~44 ms per OLED frame.

## 3. Priority justification

| Order | Reason |
|---|---|
| InputTask (5) highest | It defines the **time stamps** used to decide who was first. It must sample every 1 ms with little jitter. Its work is tiny (≈ 60 µs in the simulator, ~6 % of one core), so it cannot starve others. |
| GameController (4) | Decides the winner as soon as an event arrives. Short, bounded work, then it blocks. It must run before the slow output tasks so a decision is never delayed by drawing. |
| FeedbackTask (3) | LED and buzzer are the main "you won" signal and are fast to update, so they come before the OLED. |
| DisplayTask (2) | Slowest job (≈ 44 ms I²C transfer per frame), and a few tens of ms delay on a screen is not noticed by people. Low priority means a long draw never delays input sampling or decisions. |
| loop console (1) | Diagnostics only. |

Rate-monotonic view: the only periodic task (1 ms) has the highest priority. The others are
event-driven with short execution times, apart from DisplayTask, which is lowest.

## 4. Inter-task communication

| Object | Type | Size | Producer → consumer | Full-queue policy |
|---|---|---|---|---|
| `gameQueue` | queue | 16 × `GameEvent` (24 B) | InputTask, timer callbacks, console test → GameController | `xQueueSend(..., 0)`: never wait; the event is dropped and counted (`gameQDrops`, `timerQDrops`) |
| `feedbackQueue` | queue | 8 × `FeedbackCmd` | GameController → FeedbackTask | timeout 0, dropped and counted (`feedbackQDrops`) |
| `displayQueue` | queue used as **mailbox** | 1 × `DisplayState` | GameController → DisplayTask | `xQueueOverwrite`: always succeeds, keeps only the newest snapshot |
| `logMutex` | mutex | – | any task → UART | `xSemaphoreTake(..., 100 ms)`; on timeout the line is dropped and counted |

**Why a mailbox for the display:** the display only needs the **latest** state. If it is busy
drawing (44 ms) while two countdown ticks arrive, drawing an old state first would be wasted
time. `xQueueOverwrite` replaces the older snapshot, so the display is never behind by more
than one frame, and the controller never blocks.

**Why a copy (snapshot):** the `DisplayState` contains the scores, the round and the state.
DisplayTask draws only from its own copy, so it never reads the controller's variables while they
are changing (no race, no lock).

## 5. Timers and timing functions

| Item | API | Why |
|---|---|---|
| 1 ms input sampling | `vTaskDelayUntil(&lastWake, 1 ms)` | fixed rate, no drift (unlike `vTaskDelay`, which counts from the end of the work) |
| Answer window 10 s | one-shot software timer `roundTimer` | no task has to wait 10 s; the callback just posts `EVT_TIMEOUT` |
| Countdown 1 s | auto-reload software timer `tickTimer` | the display is refreshed once per second while a round is open |
| Pattern steps (melody, blinking) | `xQueuePeek(feedbackQueue, …, step)` | waits like `vTaskDelay`, but stops at once when a new command arrives (for example RESET during a melody) |
| Console polling | `vTaskDelay(50 ms)` | low-priority background work |
| Latency measurement | `esp_timer_get_time()` (µs) | the FreeRTOS tick (1 ms) is too coarse to measure 130 µs |

`delay()` is used **only once** in `setup()` (200 ms, to let the UART start before the first
message), before any game timing exists. All scheduling uses FreeRTOS functions.

**Stale timer events:** each time a round starts, the round number is stored as the timer ID
(`vTimerSetTimerID`). The callbacks put this number into the event. The controller ignores a
TICK or TIMEOUT whose round does not match, or that arrives when the state is not OPEN. This
handles the race where a timer expires just as the controller stops it.

**Timer resolution:** the software timer counts ticks (1 ms). The measured answer window was
**9999.399 ms** for a nominal 10000 ms, because the round can start anywhere inside the current
tick. The expected error is between −1 ms and 0 ms, and the measurement agrees with that.

## 6. Input handling, debouncing and "who was first"

Each button has a small debouncer (`updateDebouncer`):

- The pin is sampled every 1 ms.
- A change is accepted only after **5 consecutive equal samples** (≈ 5 ms stable). Any bounce
  restarts the count.
- The time stamp `pressUs` is the time of the **first sample of the stable run**. `confirmUs` is the
  time the change was accepted (≈ 4 ms later).
- Only presses (released → pressed) create events. Holding a button creates one event.
  Releases create none.

**First press:** the four player buttons are sampled in the same loop. A press that is confirmed
in an earlier scan is earlier. Its event is in the queue first, and the controller declares it the
winner at once.

**Near-simultaneous presses (the brief requires an explanation):** presses that are confirmed
in **the same 1 ms scan** cannot be ordered, because the system has 1 ms resolution. They are sent
as **one event with several bits set**, and the controller declares a **TIE**: the tied LEDs
blink, no point is given, and the teacher asks again with START. We chose this because it is
fair and simple to explain. A random or fixed-order tie-break would give an advantage that the
players did not earn.

Measured in Wokwi:
- P1 and P4 pressed in the same instant → `TIE round 3: P1+P4 confirmed in the same 1 ms scan`.
- P3 pressed ≈ 80–100 ms before P1 → P3 won, and P1 was logged as ignored.
- P2 then P3 with only ≈ 4 ms between them → P3 was declared and P2 was confirmed 1 ms later.
  When presses are closer together than the contact bounce and the input path (browser → simulator)
  uncertainty, the order is not reliable. Our rule is "first press that is **stable for 5 ms**".
  This is a known limitation (see the testing report).

**Deadline vs debounce (CLOSING state):** a press that starts at 9.998 s is only confirmed at
≈ 10.002 s, after the timeout event. The controller therefore does not end the round as soon as
the timeout arrives. It enters **CLOSING** and waits a 10 ms grace period (longer than the
debounce time). A press with `pressUs` before the deadline still wins. This logic is implemented
but could not be triggered on purpose in the simulator, so it is **untested** (see the testing report).

## 7. Real-time issues and how they are handled

| Issue | Where it could happen | How it is handled |
|---|---|---|
| **Race condition** on game data | display, LEDs and the console reading the scores while they change | Single owner (GameController). Display and feedback get **copies** via queues. Statistics have one writer per field, and 32-bit reads are atomic on the Xtensa CPU. |
| **Race: timer vs stop** | timer fires just as a press is decided | round number in the timer ID, state check; stale events are ignored and logged |
| **Shared UART** | lines from different tasks mixed together | `logMutex`; the text is formatted **before** taking the mutex, so it is held only while the bytes are written |
| **Deadlock** | tasks waiting for each other | Only one mutex exists, and no task takes it while holding anything else or waits on a queue while holding it. All queue sends use timeout 0 or overwrite, so no task blocks on a full queue → no circular wait is possible. |
| **Priority inversion** | low-priority console holds `logMutex` while GameController (p4) wants to log | FreeRTOS mutexes use **priority inheritance**: the console is raised to p4 until it gives the mutex. InputTask (p5) never uses the mutex, so input sampling is never affected. GameController sends its LED/display commands **before** it logs, so a blocked log line does not delay the visible result. |
| **Queue overflow** | many events at once | 16 slots for an event rate of a few per second. Producers never block; drops are counted. Overflow test: 40 events sent by a higher-priority producer → 16 accepted, 24 rejected, nothing blocked (measured). |
| **Stack overflow** | deep calls (`snprintf`, Adafruit GFX) | every task's high-water mark was measured: at least 2004 B free on every task after 20+ rounds |
| **Heap leak** | – | no dynamic allocation after `setup()`; free heap stayed 323332 B (min ever 323332 B) |
| **CPU load** | 1 ms sampling | InputTask uses ≈ 60 µs per 1000 µs ≈ 6 % of core 1 in Wokwi. On real hardware, `digitalRead` should be much faster than in the simulator. This was not measured on hardware. |
| **Reset in the middle of a round** | timers running, melody playing | RESET stops both timers. FeedbackTask aborts the current pattern, because `xQueuePeek` sees the new command. Late timer events are ignored by the round check. |
| **Simultaneous events** | press + timeout, two presses | same-scan presses → TIE; press vs timeout → CLOSING grace rule; all events are serialized through one queue and one consumer |

## 8. Timing budget (simulation)

| Path | Measured in Wokwi | Main part |
|---|---|---|
| Contact stable → press confirmed | ≈ 4 ms | debounce (by design) |
| Confirmed → winner decided | 130–147 µs | queue transfer + controller logic |
| Contact stable → winner LED on | 5.3–5.8 ms | debounce + decision + FeedbackTask runs after the controller has finished logging |
| Contact stable → OLED updated | 50–75 ms | the I²C frame transfer alone takes ≈ 44 ms |
| Answer window | 9999.399 ms (nominal 10000) | tick quantization |
| Input sampling period | max 1521 µs (nominal 1000) | scheduling jitter in the simulator |

These are **soft real-time** results from one simulation run. No hard real-time guarantee is
claimed: the numbers were not measured on a physical ESP32-S3, and Wokwi is not cycle-accurate.
The design goal is that the **decision** (who was first) depends only on InputTask time stamps
and not on how fast the slow outputs are.

## 9. Alternatives considered

| Alternative | Why not chosen |
|---|---|
| GPIO interrupt per button | µs time stamps, but switch bounce causes bursts of interrupts on both edges and needs extra filtering. 1 ms polling with `vTaskDelayUntil` is simpler, bounded (6 inputs per scan) and its resolution is explained in the tie rule. |
| One big task with `delay()` | not allowed, and a melody or OLED frame would block input |
| Mutex around the OLED | would work, but then several tasks would share I²C and wait on each other. Ownership + mailbox gives no waiting at all. |
| Event groups / task notifications for presses | they carry no data (time stamp, mask). A queue keeps the order and the data together. |
