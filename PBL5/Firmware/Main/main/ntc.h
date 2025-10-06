#pragma once
#include <Arduino.h>
#include <math.h>

// Config NTC
#define NTC_PIN 15          // Chân ADC ESP32
#define VCC 3.3             // Điện áp tham chiếu
#define R_FIXED 100000.0    // Điện trở chuẩn 100kΩ
#define R0 100000.0         // 100kΩ tại 25°C
#define T0 298.15           // 25°C = 298.15K
#define BETA 3950.0         // Hệ số Beta

// Biến toàn cục
extern float ntcTempC;

// Hàm đọc NTC
inline void ntc_update() {
  int adcValue = analogRead(NTC_PIN);
  float Vout = (adcValue / 4095.0) * VCC;  // ESP32 ADC 12-bit

  float Rntc = R_FIXED * (Vout / (VCC - Vout));
  float tempK = 1.0 / ((1.0/T0) + (1.0/BETA) * log(Rntc / R0));
  ntcTempC = tempK - 273.15;
  Serial.print("NTC Temp: ");
  Serial.print(ntcTempC);
  Serial.println(" °C");
  //delay(1000);
}
