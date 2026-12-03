# Queue and timer interaction

```mermaid
sequenceDiagram
    participant IN as InputTask (p5)
    participant GQ as gameQueue
    participant GC as GameController (p4)
    participant TS as Timer service (p1)
    participant FQ as feedbackQueue
    participant DQ as displayQueue
    IN->>GQ: EVT_START
    GQ->>GC: receive
    GC->>TS: xTimerStart(roundTimer 10 s), xTimerStart(tickTimer 1 s)<br/>timer ID = round number
    GC->>FQ: FB_START (beep)
    GC->>DQ: snapshot OPEN, 10 s
    loop every 1 s while OPEN
        TS->>GQ: EVT_TICK(round)
        GQ->>GC: receive
        GC->>DQ: snapshot OPEN, remaining s
    end
    alt a player presses first
        IN->>GQ: EVT_PRESS(mask, pressUs)
        GQ->>GC: receive -> WINNER or TIE
        GC->>TS: xTimerStop(both)
        GC->>FQ: FB_WINNER(mask)
        GC->>DQ: snapshot WINNER
    else nobody presses
        TS->>GQ: EVT_TIMEOUT(round)
        GQ->>GC: receive -> CLOSING (10 ms grace)
        Note over GC: a press that started before the deadline<br/>but is confirmed by the debouncer during<br/>the grace time still wins
        GC->>FQ: FB_TIMEOUT
        GC->>DQ: snapshot TIME UP
    end
```
