import serial
import matplotlib.pyplot as plt
import matplotlib.gridspec as gridspec
from matplotlib.animation import FuncAnimation
import numpy as np
from collections import deque

# ── config ────────────────────────────────────────────────────────────────────
PORT          = "COM6"
BAUD          = 115200
SAMPLE_RATE   = 25.0
BUFFER_SIZE   = 128
SNR_THRESHOLD = 4.0
RAW_DISPLAY   = int(SAMPLE_RATE * 8)   # 8 seconds of raw samples
SMOOTH_ALPHA  = 0.3                    # FFT exponential smoothing

# ── derived ───────────────────────────────────────────────────────────────────
freqs      = np.arange(1, BUFFER_SIZE // 2) * (SAMPLE_RATE / BUFFER_SIZE)
BAR_W      = freqs[1] - freqs[0]
t_axis     = np.linspace(-RAW_DISPLAY / SAMPLE_RATE, 0, RAW_DISPLAY)
raw_buf    = deque([np.nan] * RAW_DISPLAY, maxlen=RAW_DISPLAY)
fft_smooth = np.zeros(len(freqs))
last_wave  = dict(freq=0.0, period=0.0, mag=0.0,
                  noise_floor=0.0, snr=0.0, is_valid=False)
warned_untagged = False

# ── figure ────────────────────────────────────────────────────────────────────
plt.style.use("dark_background")
fig = plt.figure(figsize=(12, 8))
fig.canvas.manager.set_window_title("Wave Monitor")
gs     = gridspec.GridSpec(2, 1, height_ratios=[2, 3], hspace=0.45)
ax_raw = fig.add_subplot(gs[0])
ax_fft = fig.add_subplot(gs[1])

# colours
C_RAW     = "#67e8f9"
C_MEAN    = "#94a3b8"
C_BAR     = "#38bdf8"
C_FLOOR   = "#94a3b8"
C_TRIGGER = "#fb923c"
C_VALID   = "#4ade80"
C_INVALID = "#f87171"

# ── raw panel artists ─────────────────────────────────────────────────────────
ax_raw.set_title("Raw signal", fontsize=10)
ax_raw.set_xlabel("Time (s)", fontsize=8)
ax_raw.set_ylabel("Acceleration (m/s²)", fontsize=8)
ax_raw.set_xlim(t_axis[0], 0)
ax_raw.set_ylim(5, 15)
ax_raw.grid(True, alpha=0.15, lw=0.5)

(raw_line,)  = ax_raw.plot(t_axis, list(raw_buf), color=C_RAW, lw=1.0, label="Raw")
mean_hline   = ax_raw.axhline(9.81, color=C_MEAN, lw=0.8, ls="--", alpha=0.6, label="Mean")
ax_raw.legend(loc="upper left", fontsize=7, framealpha=0.3)

# ── FFT panel artists ─────────────────────────────────────────────────────────
ax_fft.set_xlabel("Frequency (Hz)", fontsize=9)
ax_fft.set_ylabel("FFT magnitude", fontsize=9)
ax_fft.set_xlim(0, SAMPLE_RATE / 2)
ax_fft.set_ylim(0, 10)
ax_fft.grid(True, alpha=0.2, lw=0.6)

bars        = ax_fft.bar(freqs, fft_smooth, width=BAR_W * 0.85,
                         color=C_BAR, alpha=0.85, label="FFT spectrum", zorder=2)
floor_line  = ax_fft.axhline(0, color=C_FLOOR,   lw=1.2, ls="--", label="Noise floor")
trig_line   = ax_fft.axhline(0, color=C_TRIGGER, lw=1.2, ls=":",  label="SNR trigger")
peak_vline  = ax_fft.axvline(0, color=C_VALID,   lw=1.4, ls="-",  alpha=0.0, zorder=3)
peak_dot    = ax_fft.scatter([], [], color=C_VALID, s=90, zorder=5, label="Peak")
peak_ann    = ax_fft.annotate("", xy=(0, 0), xytext=(6, 6),
                              textcoords="offset points", fontsize=8, color=C_VALID)
fft_title   = ax_fft.set_title("Waiting for ESP32 data…", fontsize=12, color=C_FLOOR, pad=8)
ax_fft.legend(loc="upper right", fontsize=8, framealpha=0.3)


def refresh_raw():
    ya = np.array(raw_buf, dtype=float)
    raw_line.set_ydata(ya)
    valid = ya[~np.isnan(ya)]
    if valid.size:
        mean = valid.mean()
        mean_hline.set_ydata([mean, mean])
        span = max(np.ptp(valid), 1.0)
        new_lo, new_hi = mean - span * 0.8, mean + span * 0.8
        cur_lo, cur_hi = ax_raw.get_ylim()
        # Only rescale y-axis if the signal moves noticeably, avoiding costly tick redraws
        if abs(new_lo - cur_lo) > 0.2 or abs(new_hi - cur_hi) > 0.2:
            ax_raw.set_ylim(new_lo, new_hi)


def refresh_fft():
    d = last_wave
    for rect, h in zip(bars, fft_smooth):
        rect.set_height(h)

    nf = d["noise_floor"]
    trig = nf * SNR_THRESHOLD
    floor_line.set_ydata([nf, nf])
    trig_line.set_ydata([trig, trig])

    pcolor = C_VALID if d["is_valid"] else C_INVALID

    if d["mag"] > 0:
        peak_vline.set_xdata([d["freq"], d["freq"]])
        peak_vline.set_alpha(0.5)
        peak_vline.set_color(pcolor)
        peak_dot.set_offsets([[d["freq"], d["mag"]]])
        peak_dot.set_color(pcolor)
        peak_ann.xy = (d["freq"], d["mag"])
        peak_ann.set_text(f'{d["freq"]:.3f} Hz')
        peak_ann.set_color(pcolor)
    else:
        peak_vline.set_alpha(0.0)
        peak_dot.set_offsets(np.empty((0, 2)))
        peak_ann.set_text("")

    top = max(10.0, fft_smooth.max() * 1.3, d["mag"] * 1.25, trig * 1.1)
    ax_fft.set_ylim(0, top)

    if d["is_valid"]:
        title = f'Wave  {d["freq"]:.3f} Hz / {d["period"]:.2f} s   SNR {d["snr"]:.2f}×'
    else:
        title = f'Calm / Non-periodic   SNR {d["snr"]:.2f}×'
    fft_title.set_text(title)
    fft_title.set_color(pcolor)


# ── serial & animation callback ───────────────────────────────────────────────
ser = serial.Serial(PORT, BAUD, timeout=0.02)
ser.reset_input_buffer()
print(f"Listening on {PORT} {BAUD} baud … close the window to stop.")


def update(_frame):
    global warned_untagged
    dirty_raw = False
    dirty_fft = False

    while ser.in_waiting:
        line = ser.readline().decode("utf-8", errors="ignore").strip()
        if not line:
            continue

        parts = line.split(",")
        tag = parts[0]

        try:
            if tag == "RAW" and len(parts) == 2:
                raw_buf.append(float(parts[1]))
                dirty_raw = True

            elif tag == "FFT" and len(parts) == len(freqs) + 1:
                raw_bins = np.array([float(x) for x in parts[1:]])
                fft_smooth[:] = SMOOTH_ALPHA * raw_bins + (1 - SMOOTH_ALPHA) * fft_smooth
                dirty_fft = True

            elif tag == "WAVE" and len(parts) == 7:
                last_wave.update(
                    freq        = float(parts[1]),
                    period      = float(parts[2]),
                    mag         = float(parts[3]),
                    noise_floor = float(parts[4]),
                    snr         = float(parts[5]),
                    is_valid    = int(parts[6]) == 1,
                )
                dirty_fft = True

            elif not warned_untagged and not line.startswith(("PeakMag:", "WAVE DETECTED", "Calm /", "PSRAM")):
                print(f"[Info] Ignoring non-CSV serial line: {line}")
                warned_untagged = True

        except ValueError:
            pass

    if dirty_raw:
        refresh_raw()
    if dirty_fft:
        refresh_fft()


ani = FuncAnimation(fig, update, interval=80, cache_frame_data=False)

try:
    plt.show()
finally:
    ser.close()
    print("Serial port closed.")