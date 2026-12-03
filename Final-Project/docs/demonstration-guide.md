# Demonstration guide – Quiz Buzzer System

Target length: about 5 minutes of demo + questions.

## Before the class

1. Open the public Wokwi project: <https://wokwi.com/projects/482421439578728449>
   (backup: new ESP32-S3 project → paste `sketch.ino` and `diagram.json` from `wokwi/`, add the
   libraries `Adafruit SSD1306` and `Adafruit GFX Library`).
2. Start the simulation once, so it is compiled. Check the speed shows ≈ 100 % and that no
   other Wokwi tab is running (a second simulation slowed Wokwi to 3 % during the labs).
3. Open the Serial Monitor panel and make it large enough to read the log.
4. Have `docs/freertos-architecture.md` (task table) and `diagrams/01-system-architecture.md`
   ready to show.
5. Hold each button for **about ¼ second** – very short clicks are rejected by the 5 ms debouncer.

## Demo script

| Step | Action | Say | Expected on screen |
|---|---|---|---|
| 1 | Start simulation | "Four tasks are created and pinned to core 1 with priorities 5, 4, 3 and 2. The boot line prints them." | log `Tasks: Input p5, Game p4 …`, OLED READY |
| 2 | Press P1 | "No question is open, so the press is ignored. The controller owns the state." | `Press P1 ignored: no question open` |
| 3 | Press START | "START opens a 10 s answer window. A one-shot software timer handles the timeout, and an auto-reload timer refreshes the countdown." | beep, OLED `GO! 10s` counting down |
| 4 | Press P2 | "InputTask samples every 1 ms with vTaskDelayUntil, debounces for 5 ms and sends the event through the queue. The controller decides in about 130 µs." | green LED, melody, `P2 FIRST!`, `WINNER … decision 130 us` |
| 5 | Press P1 and P3 | "The round is decided. Late presses are ignored." | `Press … ignored: round already decided` |
| 6 | START, then do nothing | "No answer: the timer posts a TIMEOUT event into the same queue." | all LEDs blink, `TIME UP`, `timer measured 9999.xxx ms` |
| 7 | START, then RESET after 2 s | "Reset during a round: timers are stopped, scores cleared. A late timer event would be ignored because of the round number." | `RESET (round aborted)`, OLED READY |
| 8 | Serial: send `o` | "The queue has 16 slots. A burst of 40 events: 16 are stored and 24 are rejected, but nothing blocks." | `OVERFLOW TEST: burst 40 -> accepted 16, rejected 24` |
| 9 | Serial: send `s` | "Measured statistics: latency, timer accuracy, queue use, stack high-water marks." | statistics block |

Optional: a tie is hard to create by hand. Show screenshot `05_tie_P1_P4_same_scan.jpg` and
explain the rule.

## Likely teacher questions and answers

1. **Why these four tasks?**
   One task for each independent activity: sampling inputs on a fixed period, deciding (state),
   signalling (LED/buzzer with timed patterns) and drawing (slow I²C). If they were combined, a
   melody or a 44 ms OLED frame would block input or decisions.

2. **Why does InputTask have the highest priority?**
   It creates the time stamps that decide who was first, so it must run every 1 ms with little
   jitter. Its work is short (≈ 60 µs in Wokwi), so it cannot starve the other tasks.

3. **Why is the display the lowest application priority?**
   It is the slowest (≈ 44 ms per frame) and the least time-critical output. People do not notice
   a few tens of ms on a screen. If it had a higher priority, a long draw could delay decisions.

4. **Where do you use a queue and why?**
   `gameQueue` carries all events (buttons, timer ticks, timeouts) to the single controller,
   in order, with their data (which button, time stamp). `feedbackQueue` carries LED/buzzer
   commands. `displayQueue` is a 1-slot mailbox that is overwritten.

5. **Where is the mutex, and why not on the OLED?**
   The mutex protects `Serial0`, which several tasks write to. The OLED has a single owner
   (DisplayTask), so no lock is needed. Others send it a copy of the state instead.

6. **What happens if two teams press at the same time?**
   Presses that are confirmed in the same 1 ms scan cannot be ordered, so it is a TIE: both LEDs
   blink, no point is given, and the teacher asks again. Presses in different scans are ordered
   by scan. This was shown in Wokwi (P1+P4 → TIE).

7. **How precise is "first"?**
   1 ms sampling resolution, and a press counts from the first sample of a 5 ms stable period.
   In the test, two presses ≈ 4 ms apart were not ordered correctly (contact bounce and input
   timing), so the honest precision is "a few ms". This is fine for people, whose reaction times
   differ by tens of ms.

8. **How does debouncing work?**
   A change is accepted only after 5 equal samples at 1 ms. Every bounce restarts the count.
   Wokwi bounce was on, and each press gave exactly one event (11 ignored presses logged = 11 made).

9. **Why vTaskDelayUntil and not vTaskDelay in InputTask?**
   `vTaskDelayUntil` wakes at fixed times (every 1 ms from the last wake time), so the period
   does not drift when the work time changes. `vTaskDelay` would add the work time to every period.

10. **Why software timers for the timeout?**
    No task has to wait 10 s. The timer service task calls a short callback that only posts an
    event to the queue. The controller does the work in task context.

11. **What if the timer fires just when a team presses?**
    The round number is stored in the timer ID, and old events are ignored. Also, after TIMEOUT
    the controller waits a 10 ms grace period (CLOSING). A press that started before the deadline
    but was still being debounced is accepted. This rule is implemented, but it could not be tested
    on purpose in the simulator.

12. **Can a deadlock happen?**
    No circular wait is possible: there is only one mutex, it is never held while waiting for
    anything else, and no task blocks on a full queue (timeout 0 or overwrite).

13. **What about priority inversion?**
    If the console (p1) holds the log mutex and the controller (p4) needs it, FreeRTOS priority
    inheritance raises the console to p4 until it gives the mutex back. InputTask never uses the
    mutex. The controller sends its LED/display commands before it logs.

14. **What if the queue becomes full?**
    Producers use timeout 0, so they never block. The event is dropped and counted. The
    overflow test showed 16 accepted and 24 rejected out of 40, and the game kept working.

15. **How did you choose the stack sizes?**
    I started with 3–4 KB and measured `uxTaskGetStackHighWaterMark` after 26 rounds:
    at least 2004 bytes free in every task, which is a safe margin.

16. **Is this hard real-time?**
    No hard guarantee is claimed. These are soft real-time measurements from the Wokwi simulator
    (decision 130–147 µs after confirm, LED ≈ 5.3–5.8 ms after the press, timer error −0.6 ms).
    It was not measured on physical hardware.

17. **Why are all tasks pinned to core 1?**
    On two cores, a low-priority task can run at the same time as a high-priority task, so the
    priority order would not mean "runs first". On one core, the priorities behave as in the lectures.

18. **Why not GPIO interrupts?**
    Interrupts give µs time stamps, but bouncing switches create bursts of interrupts and need
    filtering anyway. Polling at 1 ms with a fixed period gives bounded CPU use and a clear,
    explainable resolution. (Lab 9 used an ISR → queue design. It is a possible improvement.)

19. **What would you improve?**
    Test on a real board, use GPIO interrupts with hardware time stamps for µs resolution, add
    "wrong answer → reopen for the other teams", and run a long soak test.

20. **What was your own contribution?**
    This is a one-person project: design, firmware, Wokwi circuit, tests and documentation.
    An AI assistant was used and is disclosed in the README.
