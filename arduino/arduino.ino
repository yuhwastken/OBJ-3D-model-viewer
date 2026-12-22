#include <Wire.h>
#include <MPU6050_light.h>  // "MPU6050_light" by rfetick
#include <VL53L0X.h>        // "VL53L0X" by Pololu

MPU6050 mpu(Wire);
VL53L0X tof;

void setup() {
  Serial.begin(115200);
  Wire.begin();
  Wire.setClock(400000);             // 400 kHz fast I2C
  Wire.setWireTimeout(3000, true);   // recover if the I2C bus hangs

  if (mpu.begin() != 0) {
    Serial.println(F("MPU6050 not found"));
    while (true) {}
  }

  tof.setTimeout(500);
  if (!tof.init()) {
    Serial.println(F("VL53L0X not found"));
    while (true) {}
  }
  tof.setMeasurementTimingBudget(20000);  // 20 ms, the high-speed setting
  tof.startContinuous();                  // back-to-back measurements

  // Optional: zero the accelerometer (keep the board flat and still)
  // mpu.calcOffsets(false, true);

  Serial.println(F("ax,ay,az,tof"));
}

void loop() {
  // Non-blocking check: continue only when a new distance is ready
  if ((tof.readReg(VL53L0X::RESULT_INTERRUPT_STATUS) & 0x07) == 0) return;

  uint16_t distance = tof.readRangeContinuousMillimeters();
  mpu.update();

  Serial.print(mpu.getAccX(), 3);
  Serial.print(',');
  Serial.print(mpu.getAccY(), 3);
  Serial.print(',');
  Serial.print(mpu.getAccZ(), 3);
  Serial.print(',');
  Serial.println(distance);
}
