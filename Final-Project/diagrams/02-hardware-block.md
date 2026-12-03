# Hardware block diagram

```mermaid
flowchart LR
    USB[USB 5 V] --> ESP
    subgraph ESP[ESP32-S3-DevKitC-1]
        G4[GPIO 4]
        G5[GPIO 5]
        G6[GPIO 6]
        G7[GPIO 7]
        G15[GPIO 15]
        G16[GPIO 16]
        G10[GPIO 10]
        G11[GPIO 11]
        G12[GPIO 12]
        G13[GPIO 13]
        G14[GPIO 14]
        G8[GPIO 8 SDA]
        G9[GPIO 9 SCL]
    end
    P1[P1 button red] --- G4
    P2[P2 button green] --- G5
    P3[P3 button blue] --- G6
    P4[P4 button yellow] --- G7
    ST[START button] --- G15
    RS[RESET button] --- G16
    G10 --- R1[220 ohm] --- L1[LED P1 red]
    G11 --- R2[220 ohm] --- L2[LED P2 green]
    G12 --- R3[220 ohm] --- L3[LED P3 blue]
    G13 --- R4[220 ohm] --- L4[LED P4 yellow]
    G14 --- BZ[Passive buzzer]
    G8 --- OLED[SSD1306 128x64 I2C 0x3C]
    G9 --- OLED
```

All buttons connect the GPIO to GND (internal pull-up, active low). LED cathodes and the buzzer go to GND. The OLED is powered from 3V3.
