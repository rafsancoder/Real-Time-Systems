# Timing of one winning press (measured in Wokwi, round 20 of the test run)

```mermaid
sequenceDiagram
    participant BTN as Button P4
    participant IN as InputTask (1 ms scan)
    participant GC as GameController
    participant FB as FeedbackTask
    participant DS as DisplayTask
    BTN->>IN: contact closes (t = 0, first stable sample)
    Note over IN: 5 equal samples needed<br/>(debounce, about 4 ms)
    IN->>GC: EVT_PRESS via gameQueue (t = about 4.0 ms)
    Note over GC: decision 130 us after confirm<br/>(t = 4.13 ms)
    GC->>FB: FB_WINNER
    FB-->>BTN: LED on (t = 5.35 ms)
    GC->>DS: snapshot WINNER
    DS-->>DS: OLED frame drawn (about 44 ms over I2C)<br/>(t = 49.9 ms)
```

Numbers from `wokwi/serial_log_test_run.txt` (statistics block). They are Wokwi simulation results, not measurements on a physical board.
