# Task communication

```mermaid
flowchart TB
    IN[InputTask p5] -->|"GameEvent PRESS / START / RESET<br/>xQueueSend, timeout 0"| GQ[(gameQueue<br/>16 x GameEvent)]
    TM[Timer callbacks<br/>timer service p1] -->|"GameEvent TICK / TIMEOUT<br/>xQueueSend, timeout 0"| GQ
    CON[console loop p1] -->|"EVT_TEST burst<br/>(overflow test only)"| GQ
    GQ -->|"xQueueReceive<br/>portMAX_DELAY"| GC[GameControllerTask p4]
    GC -->|"FeedbackCmd<br/>xQueueSend, timeout 0"| FQ[(feedbackQueue<br/>8 x FeedbackCmd)]
    GC -->|"DisplayState snapshot<br/>xQueueOverwrite"| DQ[(displayQueue<br/>mailbox, 1 slot)]
    FQ --> FB[FeedbackTask p3]
    DQ --> DS[DisplayTask p2]
    GC -.->|logf| M{{logMutex}}
    DS -.->|logf| M
    CON -.->|logf| M
    M -.-> U[Serial0]
```

No producer ever blocks on a full queue: sends use timeout 0 (dropped items are counted) and the display mailbox is overwritten.
