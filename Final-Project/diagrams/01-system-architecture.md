# System architecture

Who owns what: every hardware resource has exactly one owner task. Arrows are FreeRTOS queues.

```mermaid
flowchart LR
    subgraph HW_IN[Inputs]
        B1[P1..P4 buttons]
        BS[START button]
        BR[RESET button]
    end
    subgraph RTOS[ESP32-S3 core 1 - FreeRTOS]
        IN["InputTask (prio 5)<br/>1 ms scan, debounce,<br/>time stamps"]
        GC["GameControllerTask (prio 4)<br/>state machine, scores,<br/>first-press decision"]
        FB["FeedbackTask (prio 3)<br/>LED + buzzer patterns"]
        DS["DisplayTask (prio 2)<br/>OLED drawing"]
        CON["loop() console (prio 1)<br/>statistics, tests"]
        TS["Timer service task<br/>roundTimer 10 s one-shot<br/>tickTimer 1 s auto-reload"]
    end
    subgraph HW_OUT[Outputs]
        LED[4 player LEDs]
        BZ[Buzzer]
        OLED[SSD1306 OLED]
        UART[Serial0 UART]
    end
    B1 & BS & BR --> IN
    IN -- "gameQueue (16)" --> GC
    TS -- "gameQueue: TICK / TIMEOUT" --> GC
    GC -- "feedbackQueue (8)" --> FB
    GC -- "displayQueue (1, overwrite)" --> DS
    FB --> LED & BZ
    DS --> OLED
    GC -. "logMutex" .-> UART
    DS -. "logMutex" .-> UART
    CON -. "logMutex" .-> UART
```
