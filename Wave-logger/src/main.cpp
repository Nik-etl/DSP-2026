#include <Arduino.h>
#include <Adafruit_MPU6050.h>
#include <Wire.h>
#include <arduinoFFT.h>

// --- HARDWARE & CONFIGS ---
Adafruit_MPU6050 mpu;

constexpr uint8_t SDA_PIN = 8; // blue
constexpr uint8_t SCL_PIN = 9; // yellow
constexpr unsigned long I2C_FREQUENCY = 400000; // I2C configured to 400 kHz (Fast mode)

constexpr uint8_t BUFFERSIZE = 128;
constexpr uint8_t SAMPLERATE = 25; // Hz (5.12 s per buffer, 12.5 Hz Nyquist limit)
constexpr uint8_t HOP_SIZE = 25;

constexpr float MIN_ABS_MAG = 0.5f;   // ignores microscopic dead-still noise
constexpr float SNR_THRESHOLD = 4.0f; // peak must be 4x taller than the average bin

// --- DATA TYPES ---
struct WaveResult {
  float frequency;
  float period;
  float magnitude;
  float noiseFloor;
  float snr;
  bool isValid;
};

// --- GLOBALS ---
float magBuffer[BUFFERSIZE];       // 3D Euclidean magnitude of raw accelerometer readings
uint8_t writeIndex = 0;            // always points to the oldest sample after incrementing
volatile bool sampleDue = true;

// --- TIMER ---
hw_timer_t* sampleTimer = nullptr;

// ISR: fires every 1/SAMPLERATE seconds
void IRAM_ATTR onSampleTimer() {
  sampleDue = true;
}

// --- FUNCTION DECLARATIONS ---
bool sampleSensor();
float calculateSNR(const float* vReal, float peakMag, float& noiseFloorOut);
WaveResult analyzeBuffer(const float* buf, uint8_t startIdx);
void logWave(const WaveResult& res);

void setup() {
  Serial.begin(115200);
  delay(300);

  // 1. Init I2C hardware
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(I2C_FREQUENCY);

  Serial.printf("PSRAM size: %u bytes\n", ESP.getPsramSize());

  // 2. Init MPU-6050
  if (!mpu.begin()) {
    Serial.println("MPU-6050 not found — run the I2C scanner first.");
    while (true) delay(1000);
  }
  mpu.setAccelerometerRange(MPU6050_RANGE_4_G); // for powerful waves
  mpu.setGyroRange(MPU6050_RANGE_250_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_5_HZ);    // hardware anti-aliasing

  // 3. Init 25 Hz hardware sampling timer
  // 80 MHz APB clock / 80 = 1 MHz timer -> 1 us resolution
  sampleTimer = timerBegin(0, 80, true);
  timerAttachInterrupt(sampleTimer, &onSampleTimer, true); // true = edge trigger
  // Fire every 1,000,000 / SAMPLERATE microseconds = 40,000 us for 25 Hz
  timerAlarmWrite(sampleTimer, 1000000 / SAMPLERATE, true); // true = auto-reload
  timerAlarmEnable(sampleTimer);
}

void loop() {
  if (sampleDue) {
    sampleDue = false;

    // Collect one sample; run DSP only when all 128 samples are ready
    if (sampleSensor()) {
      WaveResult wave = analyzeBuffer(magBuffer, writeIndex);
      logWave(wave);
    }
  }
}

// --- 1. ACQUISITION ---
// Reads MPU-6050, stores raw 3D Euclidean magnitude, returns true when buffer is full
bool sampleSensor() {
  static uint8_t samplesCollected = 0;
  static uint8_t hopCount = 0;

  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  float ex = a.acceleration.x;
  float ey = a.acceleration.y;
  float ez = a.acceleration.z;
  float mag = sqrtf(ex * ex + ey * ey + ez * ez);

  magBuffer[writeIndex] = mag;
  Serial.printf("RAW,%.3f\n", mag);

  writeIndex = (writeIndex + 1) % BUFFERSIZE;

  // Fill first buffer
  if (samplesCollected < BUFFERSIZE) {
    samplesCollected++;
    if (samplesCollected == BUFFERSIZE) {
      hopCount = 0;
      return true;
    }
    return false;
  }

  // After first buffer fill, trigger every HOP_SIZE samples
  hopCount++;
  if (hopCount >= HOP_SIZE) {
    hopCount = 0;
    return true;
  }
  return false;
}

// --- 2. DSP: SPECTRAL SNR (CA-CFAR) ---
// Compares peak magnitude against the average of all non-peak frequency bins
float calculateSNR(const float* vReal, float peakMag, float& noiseFloorOut) {
  constexpr int halfBins = BUFFERSIZE / 2; // 64 bins up to Nyquist
  int peakBin = 1;

  // Find the index of the tallest bin (skip bin 0 = DC)
  for (int i = 2; i < halfBins; i++) {
    if (vReal[i] > vReal[peakBin]) {
      peakBin = i;
    }
  }

  // Average all bins except the peak and its +/- 1 Hann-window guard cells
  float noiseSum = 0.0f;
  int noiseCount = 0;
  for (int i = 1; i < halfBins; i++) {
    if (i >= peakBin - 1 && i <= peakBin + 1) continue;
    noiseSum += vReal[i];
    noiseCount++;
  }

  noiseFloorOut = noiseSum / noiseCount;
  if (noiseFloorOut <= 0.0001f) return 0.0f; // guard against divide-by-zero

  return peakMag / noiseFloorOut;
}

// --- 3. DSP: FFT PIPELINE ---
// Removes DC offset, applies Hann window, computes FFT, and validates periodicity
WaveResult analyzeBuffer(const float* buf, uint8_t startIdx) {
  float vReal[BUFFERSIZE];
  float vImag[BUFFERSIZE] = {0.0f};

  // Remove DC offset (gravity ~9.81 m/s^2) using this buffer's  mean
  // Unwrap circular buffer in chronological order (oldest -> newest) and sum for mean
  float magSum = 0.0f;
  for (int n = 0; n < BUFFERSIZE; n++) {
    vReal[n] = buf[(startIdx + n) % BUFFERSIZE];
    magSum += vReal[n];
  }
  float magMean = magSum / BUFFERSIZE;

  // Remove DC offset
  for (int n = 0; n < BUFFERSIZE; n++) {
    vReal[n] -= magMean;
  }

  // Run FFT
  ArduinoFFT<float> FFT = ArduinoFFT<float>(vReal, vImag, BUFFERSIZE, SAMPLERATE);
  FFT.windowing(FFT_WIN_TYP_HANN, FFT_FORWARD); // Hann filter to taper edges to prevent spectral leakage
  FFT.compute(FFT_FORWARD);
  FFT.complexToMagnitude(); // unscaled magnitude in bins 1..63

  float peakFreq = 0.0f;
  float peakMag = 0.0f;
  FFT.majorPeak(&peakFreq, &peakMag);

  // Validate wave using absolute floor + dynamic SNR
  float noiseFloor = 0.0f;
  float snr = calculateSNR(vReal, peakMag, noiseFloor);
  bool valid = (peakFreq > 0.0f) && (peakMag >= MIN_ABS_MAG) && (snr > SNR_THRESHOLD);

  WaveResult res;
  res.frequency = peakFreq;
  res.period = (peakFreq > 0.0f) ? (1.0f / peakFreq) : 0.0f;
  res.magnitude = peakMag;
  res.noiseFloor = noiseFloor;
  res.snr = snr;
  res.isValid = valid;

    // Print 63 FFT magnitude bins (skip bin 0 = DC)
  Serial.print("FFT");
  for (int i = 1; i < BUFFERSIZE / 2; i++) {
    Serial.printf(",%.2f", vReal[i]);
  }
  Serial.println();

  // Print summary metadata
  Serial.printf("WAVE,%.3f,%.3f,%.2f,%.2f,%.2f,%d\n",
                res.frequency, res.period, res.magnitude,
                res.noiseFloor, res.snr, res.isValid ? 1 : 0);

  return res;
}

// --- 4. OUTPUT ---
// Handles all Serial logging (swap or extend here later for SD card / LoRa / Wi-Fi)
void logWave(const WaveResult& res) {
  Serial.printf("PeakMag: %.2f | NoiseFloor: %.2f | SNR: %.2fx\n",
                res.magnitude, res.noiseFloor, res.snr);

  if (res.isValid) {
    Serial.printf("WAVE DETECTED -> Freq: %.3f Hz | Period: %.3f s\n\n",
                  res.frequency, res.period);
  } else {
    Serial.println("Calm / Non-periodic motion\n");
  }
}