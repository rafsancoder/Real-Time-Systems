# Hardware design – Quiz Buzzer System

The hardware was built and tested in the **Wokwi simulator** (`wokwi/diagram.json`). It has
**not** been built on a physical board. The notes for real hardware below are design
recommendations, not tested results.

## Block diagram

See [`../diagrams/02-hardware-block.md`](../diagrams/02-hardware-block.md).

```
             +-------------------------------+
 P1  btn --->| GPIO 4                GPIO 10 |--220R--> LED P1 (red)    --> GND
 P2  btn --->| GPIO 5                GPIO 11 |--220R--> LED P2 (green)  --> GND
 P3  btn --->| GPIO 6                GPIO 12 |--220R--> LED P3 (blue)   --> GND
 P4  btn --->| GPIO 7                GPIO 13 |--220R--> LED P4 (yellow) --> GND
 START btn ->| GPIO 15               GPIO 14 |--------> passive buzzer  --> GND
 RESET btn ->| GPIO 16                       |
             |        ESP32-S3-DevKitC-1     |
             | GPIO 8 (SDA) / GPIO 9 (SCL) ---+--> SSD1306 OLED (3V3, GND, 0x3C)
             +-------------------------------+
 (every button: GPIO <-> button <-> GND, internal pull-up, pressed = LOW)
```

## Bill of materials

| # | Part | Qty | Notes |
|---|---|---|---|
| 1 | ESP32-S3-DevKitC-1 (N8 or N8R8) | 1 | dual-core 240 MHz, Arduino-ESP32 core 3.x |
| 2 | SSD1306 OLED 0.96", 128 × 64, I²C | 1 | address 0x3C, 3.3 V |
| 3 | Tactile push button 12 mm (red, green, blue, yellow) | 4 | player buttons P1–P4 |
| 4 | Tactile push button (white / black) | 2 | START and RESET (teacher) |
| 5 | LED 5 mm red, green, blue, yellow | 4 | one per player |
| 6 | Resistor 220 Ω, ¼ W | 4 | LED series resistors |
| 7 | Passive piezo buzzer | 1 | driven with a PWM tone (LEDC) |
| 8 | Breadboard + jumper wires | – | |
| 9 | USB cable (data) | 1 | power and Serial Monitor |

No external pull-up resistors are needed: the ESP32-S3 internal pull-ups are used
(`INPUT_PULLUP`).

## Pin table

| Signal | GPIO | Direction | Electrical | Software owner |
|---|---|---|---|---|
| P1 button | 4 | input | pull-up, active LOW | InputTask |
| P2 button | 5 | input | pull-up, active LOW | InputTask |
| P3 button | 6 | input | pull-up, active LOW | InputTask |
| P4 button | 7 | input | pull-up, active LOW | InputTask |
| START button | 15 | input | pull-up, active LOW | InputTask |
| RESET button | 16 | input | pull-up, active LOW | InputTask |
| LED P1 (red) | 10 | output | 220 Ω to LED anode | FeedbackTask |
| LED P2 (green) | 11 | output | 220 Ω to LED anode | FeedbackTask |
| LED P3 (blue) | 12 | output | 220 Ω to LED anode | FeedbackTask |
| LED P4 (yellow) | 13 | output | 220 Ω to LED anode | FeedbackTask |
| Buzzer | 14 | output (LEDC PWM) | buzzer + to GPIO, – to GND | FeedbackTask |
| OLED SDA | 8 | I²C | 400 kHz | DisplayTask |
| OLED SCL | 9 | I²C | 400 kHz | DisplayTask |
| UART TX/RX | 43/44 | Serial0 115200 | USB-UART bridge | shared, logMutex |

### Why these pins

- GPIO 8 / 9 are the default I²C pins of the ESP32-S3 in the Arduino core (also used in Lab 8).
- The strapping pins (GPIO 0, 3, 45, 46) and the pins used by flash / PSRAM (GPIO 26–37 on
  N8R8 modules) are avoided.
- GPIO 19 / 20 (native USB) and 43 / 44 (UART0) are left free.
- The onboard RGB LED (GPIO 38/48) is not used, so it cannot be confused with a player LED.

## Electrical notes (design calculations, not measurements)

| Item | Calculation | Result |
|---|---|---|
| Red / yellow LED current | (3.3 V − 2.0 V) / 220 Ω | ≈ 6 mA |
| Green / blue LED current | (3.3 V − ~2.9 V) / 220 Ω | ≈ 2 mA (dimmer; 100 Ω could be used for blue) |
| Total LED current, all on | 2 × 6 + 2 × 2 mA | ≈ 16 mA (well below the ESP32-S3 GPIO limits) |
| Button current when pressed | 3.3 V / ~45 kΩ internal pull-up | ≈ 0.07 mA |

- A **passive** piezo buzzer draws only a few mA and can be driven directly. A magnetic buzzer
  needs a transistor (e.g. 2N2222 + 1 kΩ base resistor) and a flyback diode.
- Mechanical buttons bounce for roughly 1–10 ms. The firmware requires 5 equal samples at 1 ms
  (≈ 5 ms stable) before accepting a change (see `freertos-architecture.md`). Wokwi buttons
  bounce by default, and this setting was kept on during testing.

## Wokwi model

`wokwi/diagram.json` contains: `board-esp32-s3-devkitc-1`, `board-ssd1306`, 6 ×
`wokwi-pushbutton` (keyboard keys 1–4, S, R can be used when the canvas has focus),
4 × `wokwi-led`, 4 × `wokwi-resistor` (220 Ω) and `wokwi-buzzer`. Libraries:
`Adafruit SSD1306`, `Adafruit GFX Library` (`wokwi/libraries.txt`).

## Operating instructions

1. Power the board over USB (or start the Wokwi simulation). The OLED shows **READY**.
2. The teacher reads a question and presses **START**. A short beep sounds and the OLED shows
   **GO!** with a 10-second countdown.
3. The first team to press its button wins: its LED lights, a two-tone melody sounds and the OLED
   shows **Px FIRST!**. Its score increases by 1. Later presses are ignored.
4. If two teams press within the same 1 ms scan, the OLED shows **TIE** and no point is given.
   The teacher repeats the question with **START**.
5. If nobody presses within 10 s, all LEDs blink with a low tone and the OLED shows **TIME UP**.
6. **START** starts the next round. **RESET** stops a running round and sets all scores to 0.
7. Optional: open the Serial Monitor (115200 baud) and send `s` for statistics.
