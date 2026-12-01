#include <Arduino.h>
#include <Adafruit_MPU6050.h>
#include <wire.h>
#include <arduinoFFT.h>

/*
  TODO

  1. remove gravity offset
  2. taper edges of 128 sample block
  3. FFT
*/

// --- HARDWARE & CONFIGS ---
Adafruit_MPU6050 mpu;

constexpr uint8_t SDA_PIN = 8; //blue
constexpr uint8_t SCL_PIN = 9; //yellow
constexpr uint8_t POT_PIN = 1; //yellow

constexpr unsigned long I2C_FREQUENCY = 400000; //I2C configured to 400KHz (Fast mode)

constexpr uint8_t BUFFERSIZE = 128;
constexpr uint8_t SAMPLERATE = 25; // Hz 

constexpr uint8_t ADC_MIN = 0;
constexpr uint16_t ADC_MAX = 4095;
constexpr float MAG_MIN = 0.09;
constexpr float MAG_MAX = 100.0;

constexpr float MIN_ABS_MAG = 0.5f;     // ignores microscopic dead-still noise
constexpr float SNR_THRESHOLD = 4.0f;   // peak must be 4x taller than the average bin

// --- Variables ---
float buffer[BUFFERSIZE][3];
float euclideanMagBuffer[BUFFERSIZE];  // magnitude of raw readings before averaging

volatile bool sampleDue = true;

// --- Timer ---
hw_timer_t* sampleTimer = nullptr;

// ISR: runs every 1/SAMPLERATE seconds
void IRAM_ATTR onSampleTimer() {
    sampleDue = true;
}

// put function declarations here:
void readMPU();
bool thresholdCalc();

void setup() {
   Serial.begin(115200);
  delay(300);
  
  // 1. Init I2C Hardware
  Wire.begin(SDA_PIN, SCL_PIN); 

    Serial.printf("PSRAM size: %u bytes\n", ESP.getPsramSize());

  if (!mpu.begin()) {
    Serial.println("MPU-6050 not found — run the I2C scanner first.");
    while (true) delay(1000);
  }
  mpu.setAccelerometerRange(MPU6050_RANGE_4_G); //for powerful waves 
  mpu.setGyroRange(MPU6050_RANGE_250_DEG);      
  mpu.setFilterBandwidth(MPU6050_BAND_5_HZ);  //good anti aliasing 

  // 80 MHz APB clock / 80 = 1 MHz timer → 1 µs resolution
  sampleTimer = timerBegin(0, 80, true);
  timerAttachInterrupt(sampleTimer, &onSampleTimer, true); // true = edge trigger
  // Fire every 1,000,000 / SAMPLERATE microseconds = 40,000 µs for 25 Hz
  timerAlarmWrite(sampleTimer, 1000000 / SAMPLERATE, true); // true = auto-reload
  timerAlarmEnable(sampleTimer);
}

void loop() {
  if(sampleDue){
    sampleDue = !sampleDue;
    readMPU();
  }
}

// scales adc values to configured magnitude thresholds
float scaleADC(int raw, int adcMin, int adcMax) {
    return MAG_MIN + ((float)(raw - adcMin) / (adcMax - adcMin)) * (MAG_MAX - MAG_MIN);
}

//determines if is a wave worth capturing
bool isWave(float peakMag){
  int raw = analogRead(POT_PIN);
  float threshold = scaleADC(raw, ADC_MIN, ADC_MAX);
  Serial.printf("Threshold: %.2f (raw ADC: %d)\n", threshold, raw);  // <-- add this


  return (peakMag > threshold) & (peakMag > MAG_MIN);
}


bool isPeriodicWave(const float* vReal, float peakMag) {
  if (peakMag < MIN_ABS_MAG) return false;

  int halfBins = BUFFERSIZE / 2; // 64
  int peakBin = 1;

  // 1. Find the index of the tallest bin
  for (int i = 2; i < halfBins; i++) {
    if (vReal[i] > vReal[peakBin]) {
      peakBin = i;
    }
  }

  // 2. Average all bins except the peak and its +/- 1 Hann-window neighbors
  float noiseSum = 0.0f;
  int noiseCount = 0;
  for (int i = 1; i < halfBins; i++) {
    if (i >= peakBin - 1 && i <= peakBin + 1) continue;
    noiseSum += vReal[i];
    noiseCount++;
  }

  float noiseFloor = noiseSum / noiseCount;
  if (noiseFloor <= 0.0001f) return false; // guard against divide-by-zero

  float snr = peakMag / noiseFloor;
  Serial.printf("PeakMag: %.2f | NoiseFloor: %.2f | SNR: %.2fx\n", peakMag, noiseFloor, snr);

  return snr > SNR_THRESHOLD;
}

//Read function
void readMPU() {
  static uint8_t writeIndex = 0;
  static float axisSum[3] = {0, 0, 0};
  float euclideanMagBuffer[BUFFERSIZE]; 
  
  // read raw sensors
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  // store raw values
  buffer[writeIndex][0] = a.acceleration.x;
  buffer[writeIndex][1] = a.acceleration.y;
  buffer[writeIndex][2] = a.acceleration.z;

  float ex = a.acceleration.x;
  float ey = a.acceleration.y;
  float ez = a.acceleration.z;
  euclideanMagBuffer[writeIndex] = sqrtf(ex*ex + ey*ey + ez*ez);
  
  // accumulate for mean
  for (int i = 0; i < 3; i++) {
    axisSum[i] += buffer[writeIndex][i];
  }

  writeIndex = (writeIndex + 1) % BUFFERSIZE;

  // buffer full
  if (writeIndex == 0) {
    float mean[3];
    float vReal[BUFFERSIZE];
    float vImag[BUFFERSIZE] = {0.0};
    float peakFreq;
    float wavePeriod;
    float peakMag;
    
    // compute mean per axis and remove it from every sample
    for (int i = 0; i < 3; i++) {
      mean[i] = axisSum[i] / BUFFERSIZE;
      axisSum[i] = 0; // reset for next buffer
    }
    
    for (int n = 0; n < BUFFERSIZE; n++) {
      for (int i = 0; i < 3; i++) {
        buffer[n][i] -= mean[i];
      }
    }

    Serial.printf("DC removed — means: x=%f  y=%f  z=%f\n", mean[0], mean[1], mean[2]);

    
    // for (int n = 0; n < BUFFERSIZE; n++) {
      // Serial.printf("%f, %f, %f\n", buffer[n][0], buffer[n][1], buffer[n][2]);
    // }

    // --- FFT ---
    
    // OLD SINGLE AXIS 
    // for (int n = 0; n < BUFFERSIZE; n++) {
    //   vReal[n] = euclideanMagBuffer[n];
    // }

    // Euclidean magnitude
    float magSum = 0;
    for (int n = 0; n < BUFFERSIZE; n++) magSum += euclideanMagBuffer[n];
    float magMean = magSum / BUFFERSIZE;

    for (int n = 0; n < BUFFERSIZE; n++) {
      vReal[n] = euclideanMagBuffer[n] - magMean;
    }

    ArduinoFFT<float> FFT = ArduinoFFT<float>(vReal, vImag, BUFFERSIZE, SAMPLERATE);
    FFT.windowing(FFT_WIN_TYP_HANN, FFT_FORWARD); //Hann filter to smooth ends of buffer, preventing spectral leakage 
    FFT.compute(FFT_FORWARD);
    FFT.complexToMagnitude(); //unscaled magnitude value showing strength of waves - 1-63 bin values up to nyquist limit.
    FFT.majorPeak(&peakFreq, &peakMag); 
    wavePeriod = 1.0 /peakFreq;
    
    if(isPeriodicWave(vReal, peakMag)){
      Serial.printf("\nPeak frequency: %f \nWave period: %f \nwave magnitude: %f\n", peakFreq, wavePeriod, peakMag);
    }

  }
}
