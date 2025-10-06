#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <FastAccelStepper.h>

#include "step.h"
#include "ldr.h"
#include "web.h"
#include "mpu6050.h" 
#include "ntc.h"

// ====== Global variables real definition ======
// Stepper engine và pointers
FastAccelStepperEngine engine;
FastAccelStepper *stepperX = nullptr;
FastAccelStepper *stepperY = nullptr;
FastAccelStepper *stepperZ = nullptr;

// Web + WiFi
Preferences preferences;
WebServer server(80);
String stored_ssid = "";
String stored_pass = "";

// Cấu hình chuyển động
long stepsSetting = stepsPerRev;
uint32_t speedHz = 800;

// Auto mode flag
bool autoMode = false;
float ntcTempC = 0.0;

void setup() {
  Serial.begin(115200);

  step_init();
  ldr_init();
  tryConnectWiFi();
  mpu_init();  

  analogReadResolution(12);

  web_init(server, preferences);
  server.begin();
}

void loop() {
  server.handleClient();
  ldr_autoLoop();
  mpu_update();
  ntc_update();
  delay(50);
}
