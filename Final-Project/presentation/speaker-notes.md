# Speaker notes – Quiz Buzzer System presentation

Extracted from `Quiz_Buzzer_System_presentation.pptx` (12 slides, about 10 minutes).

## Slide 1 – Quiz Buzzer System

Hello. My project is a quiz buzzer system for four teams, built on the ESP32-S3 with FreeRTOS. It is project idea number 10 from the course list. I did the project alone. The question the system must answer in real time is: who pressed first? Everything I show was tested in the Wokwi simulator, not on a physical board.

## Slide 2 – The task: find the first team, fairly

The approved idea says: build a quiz buzzer, find the first team, signal the winner, ignore other presses until a new round, and explain what happens when two buttons are pressed almost at the same time. The Moodle brief adds the RTOS requirements on the right: at least three tasks, a queue, two priorities, FreeRTOS timing, a mutex where something is shared, and handling of reset or timeout.

## Slide 3 – Hardware and pin assignment

The hardware is an ESP32-S3 DevKitC-1 with four colored player buttons, a START and a RESET button for the teacher, four LEDs with 220 ohm resistors, a passive buzzer driven with PWM and an SSD1306 OLED on I2C. The right column is important: every piece of hardware has exactly one owner task. Only the serial port is shared, and it is protected by a mutex.

## Slide 4 – Architecture: one owner per resource

This is the core of the design. InputTask samples the buttons and sends events into gameQueue. The software timers send their tick and timeout events into the same queue. The game controller is the only reader, so all events are handled one at a time and in order. It is the only task that owns the game state, so the state needs no lock. It sends commands to the feedback task and a snapshot to the display task. The only shared resource is the serial port, which is why it has the mutex.

## Slide 5 – Four useful tasks, ordered by urgency

InputTask has the highest priority because its time stamps decide who was first, so it must sample every millisecond with little jitter. Its work is tiny, about 60 microseconds in the simulator. The controller is next, so a decision is never delayed by output work. The LEDs and buzzer come before the OLED, because one OLED frame takes about 44 milliseconds. I pinned all tasks to core 1: on two cores a low-priority task can run at the same time as a high-priority one, and then the priority order is harder to explain.

## Slide 6 – Queues, a mailbox and one mutex

gameQueue carries every event with its data: which buttons and when. Because there is exactly one reader, the game state can never be changed by two tasks at once. The feedback queue carries LED and buzzer commands. The display queue is a one-slot mailbox: xQueueOverwrite always succeeds and keeps only the newest snapshot, because drawing old states is wasted time. The mutex protects the serial port. All sends use timeout zero or overwrite, so no task can block on a full queue.

## Slide 7 – Timing: sampling, timers, states

InputTask uses vTaskDelayUntil, so it wakes at fixed 1 millisecond steps without drift. The 10-second answer window is a one-shot software timer and the countdown is an auto-reload timer. Their callbacks only post an event. I store the round number as the timer ID, so a timer event that belongs to an old round is ignored. The state machine lives in the controller. CLOSING is a short 10 ms grace state after the timeout; I explain it on the next slide. The measured timeout was 9999.4 milliseconds, which matches the 1 ms tick.

## Slide 8 – Who was first? The tie rule

Every button is sampled once per millisecond. A change is accepted only after five equal samples, and any bounce restarts the count. All four player buttons are sampled in the same scan. A press confirmed in an earlier scan wins. If two presses are confirmed in the same scan, the system cannot order them, so it declares a tie, gives no point, and the teacher asks again. I think this is fairer than a random winner. The screenshot shows a real tie in Wokwi. One limitation: presses about 4 ms apart were not always ordered correctly. The grace state handles a press that starts before the deadline but is still being debounced; that rule is implemented but I could not trigger it in the simulator.

## Slide 9 – Real-time problems handled

Race conditions are avoided by ownership: the state has one owner, and others get copies. Deadlock cannot happen because there is only one mutex, it is never nested, and no task blocks on a full queue. Priority inversion on the log mutex is limited by priority inheritance, and the input task never takes the mutex. Queue overflow is handled by never blocking and counting drops, and I tested it. Stacks were measured, and reset during a round stops the timers and aborts the current melody.

## Slide 10 – Testing: 15 tests in one Wokwi run

I ran fifteen tests in one continuous simulation. Fourteen passed completely. In test six, two presses about 4 ms apart gave exactly one winner, but not the one I pressed first in the browser, so I document that as a limitation. Twenty random rounds gave exactly the planned scores. The overflow test sent 40 events: 16 were stored and 24 rejected, without blocking anything. I could not test the grace rule, and I did not test on physical hardware.

## Slide 11 – Measured results (Wokwi simulation)

These numbers come from the firmware's own measurements in the simulator. The decision takes about 130 microseconds after a press is confirmed. The LED turns on about 5.3 milliseconds after the contact becomes stable, and most of that is the intentional debounce. The OLED is the slowest output at about 50 milliseconds, which is why it has the lowest priority. These are simulation results, not physical measurements, so I do not claim hard real-time guarantees.

## Slide 12 – Conclusion

To conclude: the system detects the first press fairly and explains the tie case. Every task, queue, timer and the mutex has a clear reason. Next steps are testing on a real board and using GPIO interrupts with microsecond time stamps for presses that are very close together. I used an AI assistant and disclosed it in the README. Thank you, and I am happy to answer questions.
