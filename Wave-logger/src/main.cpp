#include <Arduino.h>
#include <Adafruit_MPU6050.h>
#include <wire.h>

// --- HARDWARE & CONFIGS ---
Adafruit_MPU6050 mpu;

constexpr uint8_t SDA_PIN = 8; //blue
constexpr uint8_t SCL_PIN = 9; //yellow
constexpr unsigned long I2C_FREQUENCY = 400000; //I2C configured to 400KHz (Fast mode)

// put function declarations here:
int myFunction(int, int);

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
  mpu.setFilterBandwidth(MPU6050_BAND_10_HZ);  //good middle ground to prevent attenuating 
}

void loop() {
  // put your main code here, to run repeatedly:
}

// put function definitions here:
int myFunction(int x, int y) {
  return x + y;
}