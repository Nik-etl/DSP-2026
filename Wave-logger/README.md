# Wave-logger

An ESP32-S3 wave period logger. It reads an MPU-6050 accelerometer, runs an FFT
on the motion signal, and reports the dominant wave frequency and period over serial.

## Signal Spec

| Parameter | Value | Notes |
| :--- | :--- | :--- |
| Target band | 0.2 – 5 Hz | 0.5 – 5 s wave period |
| Sample rate | 25 Hz | 12.5 Hz Nyquist, headroom for anti-aliasing |
| Buffer size | 128 samples | 5.12 s window per FFT |

## How It Works

1. **Acquisition** — a hardware timer fires at 25 Hz; each tick reads the
   accelerometer and stores the 3D Euclidean magnitude in a ring buffer.
2. **DSP** — once 128 samples are collected: remove DC offset (gravity),
   apply a Hann window, run the FFT, and find the major peak.
3. **Validation** — a peak counts as a real wave only if it clears an absolute
   magnitude floor and a spectral SNR threshold (peak vs. average bin).
4. **Output** — logs peak magnitude, noise floor, SNR, frequency, and period
   over serial.

## Hardware

| Part | Detail |
| :--- | :--- |
| Board | ESP32-S3-DevKitC-1 |
| Sensor | MPU-6050 over I²C (400 kHz) |
| Wiring | SDA = GPIO 8 (blue), SCL = GPIO 9 (yellow) |

Sensor config: ±4 g range, 5 Hz hardware low-pass (analog anti-aliasing).

## Build & Run

Built with [PlatformIO](https://platformio.org/).

```bash
pio run              # compile
pio run -t upload    # flash
pio device monitor   # serial output @ 115200 baud
```

## Tuning

Key constants live at the top of `src/main.cpp`:

| Constant | Purpose |
| :--- | :--- |
| `SAMPLERATE` | Sampling frequency (Hz) |
| `BUFFERSIZE` | FFT window length |
| `MIN_ABS_MAG` | Ignores dead-still sensor noise |
| `SNR_THRESHOLD` | Peak must be this many times the average bin |

## Layout

```
Wave-logger/
├── src/main.cpp      # firmware
├── platformio.ini    # board, framework, library deps
├── include/ lib/ test/
└── .pio/             # build output (ignored)
```

## Limitations 

- Can not measure long swells (5.12s window limit)

- Will not identify choppy waves, the peak to average threshold cuts out narrowband SNR.

- If vibrations are steady it will pick up false positives

- update lag, no sliding window so 5.12s delay.

## AI Usage

* **Tool used: Claude (Anthropic)**
* **How I used it: Used for cleaning and refactoring code, validating logic, and creating a README template**
* **What I verified or changed: my core pipeline logic remained after claude refactored the code**