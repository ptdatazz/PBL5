#pragma once
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

Adafruit_MPU6050 mpu;
float pitch = 0, roll = 0, yaw = 0;

inline void mpu_init() {

  Wire.begin(13,14);
  if (!mpu.begin()) {
    Serial.println("MPU6050 not found!");
    while (1) delay(10);
  }
  mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
  mpu.setGyroRange(MPU6050_RANGE_500_DEG);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
  Serial.println("MPU6050 initialized.");
}

inline void mpu_update() {
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);

  // Công thức đơn giản tính pitch/roll từ accel
  pitch = atan2(a.acceleration.y, a.acceleration.z) * 180 / PI;
  roll  = atan2(-a.acceleration.x, a.acceleration.z) * 180 / PI;

  // yaw đơn giản: tích phân gyro.z (cần Kalman/Complementary filter nếu muốn mượt)
  static unsigned long lastTime = millis();
  float dt = (millis() - lastTime) / 1000.0;
  lastTime = millis();
  yaw += g.gyro.z * dt; 
}
