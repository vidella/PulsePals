# PulsePals 💜

**A fingertip PPG heart-rate monitor with on-device signal processing and personal-baseline feedback, presented through animated pets.**

An ESP32 samples infrared photoplethysmography (PPG) from a MAX30102 sensor at 100 Hz, filters the signal, estimates heart rate by autocorrelation, and compares it with an adaptive personal baseline. Depending on the result it suggests slow paced breathing or a movement break. It also runs a Pomodoro timer and scheduled break reminders, with BT21-style pixel pets as the interface on a 0.96" OLED.

![PulsePals](images/device-front.jpg)

> ⚠️ Educational prototype, **not a medical device**. Heart rate alone cannot measure stress; the "stress check" is a heuristic estimate.

**Documentation**

| | |
| --- | --- |
| 🔬 [Research notes](docs/RESEARCH.md) | Sensing principle, signal processing, formulas, design decisions, testing, limitations, references |
| 🛠️ [Build guide](docs/BUILD.md) | Parts list, wiring, software setup, controls, troubleshooting |

---

## Why I built this

I spend long hours in front of a computer studying and working, and I drink a lot of coffee. I first built my own pets app for my computer to remind me to take breaks and run Pomodoro so I could focus. But sometimes after too much coffee my heart races and I don't notice until later.

So I built a physical version that can *measure* it and give me a hint to stand up, breathe or walk. Obviously your body already gives you signals you can listen to, so this isn't a replacement. I made it a fun way to notice them. I'm also interested in biomedical devices and am pursuing further study in biomedical engineering, so this was my way of learning how a real sensing device works: the optics, the signal processing and the limits.

---

## Features

| | |
| --- | --- |
| 🐾 Heartbeat pets | Pet bounces on each detected beat. Hold button to switch pet. |
| 💓 Stress check | 20 s fingertip check: calm / a bit tense / stressed, compared with **your own** baseline. |
| 🌬️ Breathing trainer | 4-4-6 paced breathing, 6 cycles (~84 s), shows BPM before and after. |
| ⏱️ Pomodoro | 25/5, long break (15 min) after every 4th session. |
| 🚶 Break reminders | Every 30 min: look far away, stretch, walk, water, squats, wrists/neck, breathing. |
| 📊 Stats | Breaks, Pomodoros, checks, baseline. Saved when powered off. |

---

## Quick start

1. Buy the parts ([Amazon list](https://www.amazon.com.au/shop/tipandtale/list/16CTN5788RZ2J?ref_=aipsflist&tag=vidella06-22)). *As an Amazon Associate I may earn from qualifying purchases, at no extra cost to you.*
2. Wire 3 modules to one I²C bus (12 wires). See the [build guide](docs/BUILD.md).
3. Upload `firmware/heartbeat_pets/heartbeat_pets.ino` with Arduino IDE.

## Status and limits

- Pipeline tested on synthetic PPG only (±4 BPM in simulation). **No validation against a reference device yet.** It is planned and described in the [research notes](docs/RESEARCH.md#testing-and-honest-limits).
- Roadmap: data logging, validation study, experimental pulse variability, soldered build and 3D-printed case.

## Credits and legal

- Libraries: Espressif, SparkFun, Adafruit, Arduino. Wiring diagram: Proto Lab.
- I used Claude (Anthropic) as a coding and writing assistant. Design decisions, assembly and testing are mine. 
- **Code:** MIT License (code only).
- **BT21:** characters and artwork belong to LINE Corporation / BT21 and their owners. This is an unofficial, non-commercial fan project. I have contacted them for permission and am waiting for a reply. The artwork is not covered by the MIT license.

**Reference:** Laborde S. et al. (2022). Effects of voluntary slow breathing on heart rate and heart rate variability: a systematic review and meta-analysis. *Neurosci Biobehav Rev* 138:104711. https://doi.org/10.1016/j.neubiorev.2022.104711 · MAX30102 datasheet: https://www.analog.com/en/products/max30102.html
