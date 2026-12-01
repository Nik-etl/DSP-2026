#include <Arduino.h>
#include <Adafruit_MPU6050.h>
#include <wire.h>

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

// put function definitions here:
void readMPU() {
  static uint8_t writeIndex = 0;
  static float gravitysum = 0;

  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);
  float readings[3] = {a.acceleration.x, a.acceleration.y, a.acceleration.z};
  
  Serial.printf("%f, %f, %f\n", readings[0], readings[1], readings[2]);
  
  //Load into a buffer safely
  for(int i = 0; i < 3; i++){
    buffer[writeIndex][i] = readings[i];
  }
  
  writeIndex = (writeIndex + 1) % BUFFERSIZE;
  if (writeIndex == 0) {
    Serial.printf("Buffer full, finding average\n"); // overwrite
    float avg = gravitysum / BUFFERSIZE;
    Serial.printf("Average gravity: %f\n", avg);
  }
  gravitysum += readings[2];
  // use a.acceleration.x / .y / .z, g.gyro.x / .y / .z
}