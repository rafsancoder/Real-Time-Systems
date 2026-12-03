# Game state machine (owned by GameControllerTask)

```mermaid
stateDiagram-v2
    [*] --> READY
    READY --> OPEN: START / start timers
    READY --> READY: press (ignored, logged)
    OPEN --> WINNER: press of one player / stop timers, +1 score
    OPEN --> TIE: presses in the same 1 ms scan / no point
    OPEN --> CLOSING: TIMEOUT event (same round)
    OPEN --> OPEN: TICK / update countdown
    CLOSING --> WINNER: press with pressUs < deadline
    CLOSING --> TIMEOUT: grace period (10 ms) over
    WINNER --> OPEN: START (next round)
    TIE --> OPEN: START (next round)
    TIMEOUT --> OPEN: START (next round)
    WINNER --> WINNER: press (ignored, too late)
    OPEN --> READY: RESET (round aborted, scores 0)
    CLOSING --> READY: RESET
    WINNER --> READY: RESET
    TIE --> READY: RESET
    TIMEOUT --> READY: RESET
```

Stale timer events (wrong round number, or state not OPEN) are ignored.
