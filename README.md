# Real-Time Systems – Lab Work

Lab assignments for the **Real Time Systems** course (Savonia University of Applied Sciences, 2026).
The labs use **FreeRTOS on the ESP32-S3** with the Arduino framework and were developed and
tested in the [Wokwi](https://wokwi.com) simulator on the ESP32-S3 DevKitC-1 board.

| Lab | Topic | Main FreeRTOS concepts | Folder |
|---|---|---|---|
| Lab 4 | Memory Detective | Task stack, TCB, heap usage (`xTaskCreate`, `xPortGetFreeHeapSize`) | [Lab-04](Lab-04/) |
| Lab 5 | FreeRTOS Queue | Producer–queue–consumer (`xQueueCreate`, `xQueueSend`, `xQueueReceive`) | [Lab-05](Lab-05/) |
| Lab 6 | Mutex Challenge: Protect a Task Parameter | Mutex, task priorities, variable lifetime (`xSemaphoreTake/Give`) | [Lab-06](Lab-06/) |
| Lab 7 | Sharing a Buffer with Semaphores | Counting semaphores + mutex, bounded producer–consumer buffer | [Lab-07-Semaphore-Buffer](Lab-07-Semaphore-Buffer/) |
| Lab 8 | Timed Study Session | Software timers (one-shot + auto-reload), task notifications, SSD1306 OLED | [Lab-08-Timed-Study-Session](Lab-08-Timed-Study-Session/) |
| Lab 9 | Timer Events in a Queue | Hardware timer ISR, `xQueueSendFromISR`, queue overflow and lost events | [Lab-09-Timer-Events-Queue](Lab-09-Timer-Events-Queue/) |

## Final project

| Project | Topic | Main FreeRTOS concepts | Folder |
|---|---|---|---|
| **Quiz Buzzer System** (approved idea #10) | 4-team quiz buzzer: first press wins, tie rule, 10 s timeout, scores, OLED, LEDs, buzzer | 4 tasks with priorities 5/4/3/2, 3 queues (one a mailbox), software timers, mutex, `vTaskDelayUntil` | [Final-Project](Final-Project/) |

The final project folder contains the report (README), source code, Wokwi circuit, test log,
screenshots, diagrams, documentation and the presentation (PPTX + PDF).

## Repository structure

```
Real-Time-Systems/
├── README.md
├── Lab-04/   sketch.ino, diagram.json, README.md, screenshots/
├── Lab-05/   rtos_queue_assignment.ino, diagram.json, README.md, screenshots/
├── Lab-06/   esp32-freertos-06-challenge-task-parameters.ino, diagram.json, README.md, screenshots/
├── Lab-07-Semaphore-Buffer/     sketch.ino, diagram.json, README.md, serial logs, screenshots/
├── Lab-08-Timed-Study-Session/  sketch.ino, diagram.json, libraries.txt, README.md, serial log, screenshots/
├── Lab-09-Timer-Events-Queue/   sketch.ino, diagram.json, README.md, serial logs, prediction, screenshots/
└── Final-Project/               README.md (report), firmware/, wokwi/, docs/, diagrams/, screenshots/, presentation/
```

Each lab folder has its own README with the objective, circuit, implementation, test results,
screenshots and answers to the assignment questions.

## How to run a lab

**In Wokwi:** no account is needed.
Create a new ESP32-S3 project on wokwi.com, paste the `.ino` file
into `sketch.ino` and the contents of `diagram.json` into `diagram.json`.

**On real hardware:** open the `.ino` file in Arduino IDE 2.x, select the *ESP32S3 Dev Module*
board, upload, and open the Serial Monitor at **115200 baud**. In Lab 6, connect an LED with a
220 Ω resistor to GPIO 4. In Lab 8, connect an SSD1306 OLED (I²C 0x3C) with SDA to GPIO 8 and
SCL to GPIO 9.

No external Arduino libraries are needed – FreeRTOS is part of the ESP32 Arduino core.
Exception: Lab 8 needs **Adafruit SSD1306** and **Adafruit GFX Library** (listed in its
`libraries.txt`; in Wokwi add them with the Library Manager). Lab 8 (`rgbLedWrite`) and Lab 9
(new hardware timer API) need Arduino-ESP32 core **3.x**.

## Note

All results in this repository were measured in the Wokwi simulator. Values on a physical
ESP32-S3 board may differ slightly.
