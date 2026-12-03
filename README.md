# Real-Time Systems – Lab Work

Lab assignments for the **Real Time Systems** course (Savonia University of Applied Sciences, 2026).
The labs use **FreeRTOS on the ESP32-S3** with the Arduino framework and were developed and
tested in the [Wokwi](https://wokwi.com) simulator on the ESP32-S3 DevKitC-1 board.

| Lab | Topic | Main FreeRTOS concepts | Folder |
|---|---|---|---|
| Lab 4 | Memory Detective | Task stack, TCB, heap usage (`xTaskCreate`, `xPortGetFreeHeapSize`) | [Lab-04](Lab-04/) |
| Lab 5 | FreeRTOS Queue | Producer–queue–consumer (`xQueueCreate`, `xQueueSend`, `xQueueReceive`) | [Lab-05](Lab-05/) |
| Lab 6 | Mutex Challenge: Protect a Task Parameter | Mutex, task priorities, variable lifetime (`xSemaphoreTake/Give`) | [Lab-06](Lab-06/) |

## Repository structure

```
Real-Time-Systems/
├── README.md
├── Lab-04/   sketch.ino, diagram.json, README.md, screenshots/
├── Lab-05/   rtos_queue_assignment.ino, diagram.json, README.md, screenshots/
└── Lab-06/   esp32-freertos-06-challenge-task-parameters.ino, diagram.json, README.md, screenshots/
```

Each lab folder has its own README with the objective, circuit, implementation, test results,
screenshots, Wokwi link and answers to the assignment questions.

## How to run a lab

**In Wokwi:** open the Wokwi link in the lab's README and press the green *Start* button.
To build your own copy, create a new ESP32-S3 project on wokwi.com, paste the `.ino` file
into `sketch.ino` and the contents of `diagram.json` into `diagram.json`.

**On real hardware:** open the `.ino` file in Arduino IDE 2.x, select the *ESP32S3 Dev Module*
board, upload, and open the Serial Monitor at **115200 baud**. In Lab 6, connect an LED with a
220 Ω resistor to GPIO 4.

No external Arduino libraries are needed – FreeRTOS is part of the ESP32 Arduino core.

## Note

All results in this repository were measured in the Wokwi simulator. Values on a physical
ESP32-S3 board may differ slightly.
