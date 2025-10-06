#pragma once
#include <FastAccelStepper.h>

// GPIO mapping cho ESP32-S3
#define X_STEP 36
#define X_DIR  37
#define Y_STEP 38
#define Y_DIR  39
#define Z_STEP 40
#define Z_DIR  41
#define EN_PIN -1   // set >=0 nếu muốn điều khiển ENABLE

// Steps per revolution
const int stepsPerRev = 200;

extern FastAccelStepperEngine engine;
extern FastAccelStepper *stepperX;
extern FastAccelStepper *stepperY;
extern FastAccelStepper *stepperZ;

inline void step_init() {
  engine.init();

  stepperX = engine.stepperConnectToPin(X_STEP);
  if (stepperX) {
    stepperX->setDirectionPin(X_DIR, true, 0);
    stepperX->setAutoEnable(false);
  }

  stepperY = engine.stepperConnectToPin(Y_STEP);
  if (stepperY) {
    stepperY->setDirectionPin(Y_DIR, true, 0);
    stepperY->setAutoEnable(false);
  }

  stepperZ = engine.stepperConnectToPin(Z_STEP);
  if (stepperZ) {
    stepperZ->setDirectionPin(Z_DIR, false, 0);
    stepperZ->setAutoEnable(false);
  }

  if (EN_PIN >= 0) {
    pinMode(EN_PIN, OUTPUT);
    digitalWrite(EN_PIN, LOW); // enable driver
  }
}

inline void step_move(char axis, int dir, long steps, uint32_t speedHz) {
  FastAccelStepper *s = nullptr;
  if (axis == 'X') s = stepperX;
  if (axis == 'Y') s = stepperY;
  if (axis == 'Z') s = stepperZ;

  if (s) {
    s->forceStopAndNewPosition(0);
    s->setSpeedInHz(speedHz);
    s->setAcceleration(1000);
    s->move(dir * steps);
  }
}

inline void step_stopX() { if (stepperX) stepperX->forceStopAndNewPosition(0); }
inline void step_stopY() { if (stepperY) stepperY->forceStopAndNewPosition(0); }
inline void step_stopZ() { if (stepperZ) stepperZ->forceStopAndNewPosition(0); }

inline void step_stopAll() {
  step_stopX();
  step_stopY();
  step_stopZ();
}

inline void step_runX(int diff, uint32_t speed) {
  if (!stepperX) return;
  stepperX->setSpeedInHz(speed);
  stepperX->setAcceleration(1000);
  if (diff > 0) stepperX->runForward();
  else stepperX->runBackward();
}

inline void step_runY(int diff, uint32_t speed) {
  if (!stepperY) return;
  stepperY->setSpeedInHz(speed);
  stepperY->setAcceleration(1000);
  if (diff > 0) stepperY->runForward();
  else stepperY->runBackward();
}
