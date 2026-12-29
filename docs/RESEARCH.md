# PulsePals research notes

[← Back to README](../README.md)

## How a fingertip becomes a number (the science)

### 1. Sensing (PPG)
The MAX30102 shines light into the fingertip and measures how much comes back (photoplethysmography). Each heartbeat pushes a pulse of blood into the finger. Blood absorbs light (Beer-Lambert: more blood, less reflected light), so reflected intensity wiggles in time with the heart. That pulsatile part (**AC**) is only about 0.1-2% of the total signal; the rest (**DC**) is skin, tissue and finger pressure. I use the infrared LED because it penetrates tissue and is less sensitive to ambient light than visible wavelengths.

### 2. Filtering
Sampling: 400 Hz, averaged 4:1, giving **fs = 100 Hz**. A high-pass removes the DC drift, a low-pass removes jitter:

```
high-pass:  y[n] = y[n-1] + α·(x[n] − x[n-1]) ... applied twice (α = 0.04)
low-pass:   s[n] = s[n-1] + β·(y[n] − s[n-1])          (β = 0.3)
```

### 3. Heart rate by autocorrelation
My first approach counted peaks. It double-counted the **dicrotic notch** (a second bump in each pulse) and lost the pulse when the baseline drifted. The SparkFun library's detector never fired at all, because it only accepts pulse heights inside a fixed raw-count window. So I estimate the **period** instead of counting peaks:

```
r(k) = Σ s[n]·s[n−k] / Σ s[n]²      over the last 5 s, lags k = 30…150
BPM  = 60·fs / k  =  6000 / k
```

The first strong peak of r(k) (≥ 85% of the maximum) is the beat period. A parabola fitted through the three points around the peak gives sub-sample precision, which matters: at 100 Hz one lag step is ~0.8 BPM at 70 BPM. The display shows the average of the last 5 estimates, and a jump filter rejects one-off outliers but accepts a persistent change.

### 4. Stress check: personal baseline, not a fixed number
Resting heart rate differs a lot between people, so "over 100 = stressed" is a poor rule. The first 3 checks (≤100 BPM) learn a baseline `B`. After that:

```
d = BPM − B
stressed  if BPM > 100 or d > 18
tense     if d > 9
calm      otherwise
B ← 0.9·B + 0.1·BPM     (only when −15 ≤ d ≤ 5, so B tracks slow change)
```

These thresholds are **my own heuristic**, not validated stress criteria. Heart rate alone can't measure stress, so treat the result as a rough "heart-rate vibe", not a diagnosis.

### 5. Why I did *not* add HRV
HRV, e.g. **RMSSD = √( mean( (RRᵢ₊₁ − RRᵢ)² ) )**, is a better autonomic marker than raw BPM, but RMSSD uses differences between beat intervals of only tens of ms. At 100 Hz my timing resolution is 10 ms and fingertip PPG peaks are blurrier than ECG R-peaks, so the error would be about as big as the signal. I chose to show nothing rather than a precise-looking wrong number. Higher sampling and validated peak timing is on the roadmap.

### 6. Breathing
Longer exhale than inhale (4-4-6). Slow paced breathing is associated with changes in heart rate and HRV in the literature (Laborde et al., 2022). My ~4 breaths/min is gentler than the ~6/min often cited, so I don't claim it's optimal.

---

## Testing and honest limits

- Developed and stress-tested on a computer with **synthetic PPG** (55-135 BPM, varied amplitude, noise, drift): within about ±4 BPM. **That is simulation, not device accuracy.**
- **Not yet validated against a reference device.** Planned: ≥30 paired readings vs a pulse oximeter or chest strap, reported with bias, MAE, RMSE and Bland-Altman limits of agreement.
- Motion, pressure, cold fingers, ambient light and skin tone affect PPG. Heart rate also rises with coffee, stairs and excitement, so it can't tell *why* it's high. No SpO₂ is calculated.

**Roadmap:** data logging + validation study · experimental pulse-variability · soldered build and 3D-printed case.

---


**Reference:** see [README](../README.md#credits-and-legal).
