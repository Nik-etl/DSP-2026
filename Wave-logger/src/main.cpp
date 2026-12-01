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
constexpr unsigned long I2C_FREQUENCY = 400000; //I2C configured to 400KHz (Fast mode)

constexpr uint8_t BUFFERSIZE = 128;
constexpr uint8_t SAMPLERATE = 25; // Hz 
constexpr float AVG_GRAVITY_Z = 8.61; //for robustness could calibrate each axis 

// --- Variables ---
float buffer[BUFFERSIZE][3];
volatile bool sampleDue = true;

// --- Timer ---
hw_timer_t* sampleTimer = nullptr;

// ISR: runs every 1/SAMPLERATE seconds
void IRAM_ATTR onSampleTimer() {
    sampleDue = true;
}

// put function declarations here:
void readMPU();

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

//Read function
void readMPU() {
  static uint8_t writeIndex = 0;
  static float axisSum[3] = {0, 0, 0};
  
  // read raw sensors
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  // store raw values
  buffer[writeIndex][0] = a.acceleration.x;
  buffer[writeIndex][1] = a.acceleration.y;
  buffer[writeIndex][2] = a.acceleration.z;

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

    // print centred buffer
    // for (int n = 0; n < BUFFERSIZE; n++) {
    //   Serial.printf("%f, %f, %f\n", buffer[n][0], buffer[n][1], buffer[n][2]);
    // }

    // --- FFT ---

    for (int n = 0; n < BUFFERSIZE; n++) {
      vReal[n] = buffer[n][2];
    }

    ArduinoFFT<float> FFT = ArduinoFFT<float>(vReal, vImag, BUFFERSIZE, SAMPLERATE);
    FFT.windowing(FFT_WIN_TYP_HANN, FFT_FORWARD); //Hann filter to smooth ends of buffer, preventing spectral leakage 
    FFT.compute(FFT_FORWARD);
    FFT.complexToMagnitude(); //unscaled magnitude value showing strength of waves - 0-63 bin values up to nyquist limit.
    FFT.majorPeak(&peakFreq, &peakMag); 
    wavePeriod = 1.0 /peakFreq;

    Serial.printf("\nPeak frequency: %f \nWave period: %f \nwave magnitude: %f\n", peakFreq, wavePeriod, peakMag);
  }
}