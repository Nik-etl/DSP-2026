import serial
import matplotlib.pyplot as plt
import numpy as np

PORT = "COM6"
BAUD = 115200
SAMPLE_RATE = 25.0
BUFFER_SIZE = 128
SNR_THRESHOLD = 4.0

# Frequency axis for bins 1..63 (0.195 Hz to 12.305 Hz)
freqs = np.arange(1, BUFFER_SIZE // 2) * (SAMPLE_RATE / BUFFER_SIZE)

ser = serial.Serial(PORT, BAUD, timeout=1)

plt.ion()
fig, ax = plt.subplots(figsize=(10, 5))

fft_bins = np.zeros(len(freqs))

print(f"Listening on {PORT}... Close the plot window to stop.")

try:
    while plt.fignum_exists(fig.number):
        raw_line = ser.readline().decode("utf-8", errors="ignore").strip()
        if not raw_line:
            plt.pause(0.05)
            continue

        parts = raw_line.split(",")

        if parts[0] == "FFT" and len(parts) == len(freqs) + 1:
            fft_bins = np.array([float(x) for x in parts[1:]])

        elif parts[0] == "WAVE" and len(parts) == 7:
            freq, period, mag, noise_floor, snr, is_valid = (
                float(parts[1]),
                float(parts[2]),
                float(parts[3]),
                float(parts[4]),
                float(parts[5]),
                int(parts[6]) == 1,
            )

            ax.clear()
            ax.bar(freqs, fft_bins, width=0.14, color="#3b82f6", alpha=0.8, label="FFT Bins")

            # Plot dynamic noise floor and SNR trigger line
            ax.axhline(noise_floor, color="gray", linestyle="--", label=f"Noise Floor ({noise_floor:.2f})")
            ax.axhline(noise_floor * SNR_THRESHOLD, color="orange", linestyle=":", label=f"SNR Trigger ({noise_floor * SNR_THRESHOLD:.2f})")

            # Highlight detected peak
            peak_color = "green" if is_valid else "red"
            status = f"WAVE: {freq:.2f} Hz ({period:.2f} s)" if is_valid else "Calm / Non-periodic"
            ax.scatter([freq], [mag], color=peak_color, s=80, zorder=5, label=f"Peak ({mag:.2f})")

            ax.set_title(f"{status}  |  SNR: {snr:.2f}x", fontsize=13, color=peak_color)
            ax.set_xlabel("Frequency (Hz)")
            ax.set_ylabel("Unscaled FFT Magnitude")
            ax.set_xlim(0, SAMPLE_RATE / 2)
            ax.set_ylim(0, max(10.0, mag * 1.25))
            ax.grid(True, alpha=0.3)
            ax.legend(loc="upper right")

            plt.draw()
            plt.pause(0.05)

except KeyboardInterrupt:
    pass
finally:
    ser.close()
    print("Serial port closed.")