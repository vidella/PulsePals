# PulsePals build guide

[← Back to README](../README.md)

## Build it

### Parts

All parts in one Amazon list: **[Parts list](https://www.amazon.com.au/shop/tipandtale/list/16CTN5788RZ2J?ref_=aipsflist&tag=vidella06-22)**

ESP32 DevKit V1 (30-pin) · MAX30102 pulse sensor · 0.96" OLED SSD1306 I²C 128×64 · small breadboard · jumper wires (M-F) · USB data cable

> *Disclosure: as an Amazon Associate I may earn from qualifying purchases, at no extra cost to you.*

### Wiring (3.3 V only)

All three devices share one I²C bus.

| ESP32 | MAX30102 | OLED |
| --- | --- | --- |
| 3V3 | VIN | VCC |
| GND | GND | GND |
| GPIO 21 (D21) | SDA | SDA |
| GPIO 22 (D22) | SCL | SCL |

MAX30102 `INT` unused. Addresses: OLED `0x3C`, sensor `0x57`.

The ESP32 has only one 3V3 pin, so use four breadboard columns as junctions (3V3, GND, SDA, SCL) and plug one wire from each device into its column: **12 wires total.**

![Wiring diagram](../hardware/pulsepals-wiring.webp)

*Made in Proto Lab. It has no DevKit V1, so an ESP32 DevKitC is shown instead. The wire-to-pin connections are the same, so follow the table above, not the board outline.*

> Check the silkscreen on your own boards. Pin order differs between brands (my OLED reads GND, VCC, SCL, SDA).

### Software
Tested: Arduino IDE 2.3.11, board **ESP32 Dev Module**, Adafruit GFX 2.0.1, Adafruit SSD1306 2.5.18, SparkFun MAX3010x 1.1.2.

1. Add `https://espressif.github.io/arduino-esp32/package_esp32_index.json` under *Settings > Additional boards manager URLs*, then install **esp32** (Espressif) in Boards Manager.
2. Install the three libraries in Library Manager.
3. Open `firmware/heartbeat_pets/heartbeat_pets.ino`. The folder name must match the `.ino` name and `pets.h` must sit beside it.
4. *Tools > Board > ESP32 Dev Module*, pick the port, **Upload** (hold BOOT if it hangs on `Connecting...`).
5. It's stored in flash, so any USB charger or power bank powers it with no computer.

### Using it
Rest a fingertip pad **lightly** on the sensor, hold still, wait ~6-7 s. Pressing hard removes the pulse.

| Screen | Tap BOOT | Hold BOOT (~0.8 s) |
| --- | --- | --- |
| Home | Menu | Next pet |
| Menu | Next item | Select |
| Pomodoro | Pause/resume | Exit |
| Break alert | Snooze 5 min | Do it |
| Breathing / check | | Exit |

A finger on the sensor for ~1.5 s on the home screen starts a check by itself.

<details>
<summary><b>Troubleshooting</b></summary>

| Problem | Fix |
| --- | --- |
| `pets.h: No such file` | Save sketch as `heartbeat_pets`, put `pets.h` in the same folder, reopen. |
| Upload stuck on `Connecting...` | Hold BOOT, try another USB cable. |
| OLED blank / sensor not found | Re-check 3V3, GND, SDA, SCL. |
| Stuck on "Listening" | Lighter pressure, hold still, cover the sensor fully, avoid bright light. |

</details>

---

