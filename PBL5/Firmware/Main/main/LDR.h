#pragma once
#include <Arduino.h>
#include "step.h"

// Pins cho cảm biến ánh sáng
#define LIGHT_XP 4
#define LIGHT_XM 5
#define LIGHT_YP 6
#define LIGHT_YM 7

// Config
const int lightThreshold = 800;
const uint32_t minSpeedHz = 200;
const uint32_t maxSpeedHz = 2000;
const int sampleSize = 5;
const unsigned long debounceDelay = 500;

// Biến global
extern bool autoMode;
extern uint32_t speedHz;

int lightXPBuffer[sampleSize];
int lightXMBuffer[sampleSize];
int lightYPBuffer[sampleSize];
int lightYMBuffer[sampleSize];
int bufferIndex = 0;
bool bufferFull = false;

int lightXPValue = 0;
int lightXMValue = 0;
int lightYPValue = 0;
int lightYMValue = 0;

unsigned long lastMoveTimeX = 0;
unsigned long lastMoveTimeY = 0;

inline void ldr_init() {
  pinMode(LIGHT_XP, INPUT);
  pinMode(LIGHT_XM, INPUT);
  pinMode(LIGHT_YP, INPUT);
  pinMode(LIGHT_YM, INPUT);
  for (int i = 0; i < sampleSize; i++) {
    lightXPBuffer[i] = lightXMBuffer[i] = lightYPBuffer[i] = lightYMBuffer[i] = 0;
  }
}

inline int calculateAverage(int *buffer, bool &full, int currentIndex) {
  long sum = 0;
  int count = full ? sampleSize : currentIndex;
  for (int i = 0; i < count; i++) sum += buffer[i];
  return count > 0 ? sum / count : 0;
}

inline void ldr_update() {
  lightXPBuffer[bufferIndex] = analogRead(LIGHT_XP);
  lightXMBuffer[bufferIndex] = analogRead(LIGHT_XM);
  lightYPBuffer[bufferIndex] = analogRead(LIGHT_YP);
  lightYMBuffer[bufferIndex] = analogRead(LIGHT_YM);

  bufferIndex = (bufferIndex + 1) % sampleSize;
  if (bufferIndex == 0) bufferFull = true;

  lightXPValue = calculateAverage(lightXPBuffer, bufferFull, bufferIndex);
  lightXMValue = calculateAverage(lightXMBuffer, bufferFull, bufferIndex);
  lightYPValue = calculateAverage(lightYPBuffer, bufferFull, bufferIndex);
  lightYMValue = calculateAverage(lightYMBuffer, bufferFull, bufferIndex);
}

inline void ldr_autoLoop() {
  if (!autoMode) return;

  static unsigned long lastCheck = 0;
  if (millis() - lastCheck < 200) return;
  lastCheck = millis();

  ldr_update();

  int diffX = lightXPValue - lightXMValue;
  int diffY = lightYPValue - lightYMValue;

  // X axis
  if (abs(diffX) > lightThreshold) {
    if (millis() - lastMoveTimeX > debounceDelay) {
      step_runX(diffX, speedHz);
      lastMoveTimeX = millis();
      Serial.printf("Auto X: diff=%d, speed=%u\n", diffX, speedHz);
    }
  } else {
    step_stopX();
  }

  // Y axis
  if (abs(diffY) > lightThreshold) {
    if (millis() - lastMoveTimeY > debounceDelay) {
      step_runY(diffY, speedHz);
      lastMoveTimeY = millis();
      Serial.printf("Auto Y: diff=%d, speed=%u\n", diffY, speedHz);
    }
  } else {
    step_stopY();
  }

  Serial.printf("Light Sensors: XP=%d, XM=%d, YP=%d, YM=%d\n",
                lightXPValue, lightXMValue, lightYPValue, lightYMValue);
}
