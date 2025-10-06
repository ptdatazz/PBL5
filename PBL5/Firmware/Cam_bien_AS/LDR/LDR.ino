/*
  ESP32-S3 CNC Shield controller (WebServer) - Hỗ trợ multi-axis, nút chéo, và điều khiển đồng thời X/Y/Z
  - Web D-Pad: Nhấn một lần để chạy số vòng từ Steps Slider
  - Nút chéo (↗, ↘, ↙, ↖) điều khiển đồng thời X và Y
  - Cho phép điều khiển Z cùng lúc với X/Y mà không dừng X/Y
  - Checkbox chọn nhiều trục và nút điều khiển chung cho multi-axis
  - WiFi config lưu Preferences, fallback AP "ESP32_Config"/"12345678"
  - Sử dụng FastAccelStepper để tạo xung STEP, tránh treo WebServer
  - Speed Slider: kéo sang phải tăng steps/s (tốc độ nhanh hơn)
  - Steps Slider: số vòng cho mỗi lần nhấn
  - Thêm chức năng auto tracking ánh sáng: So sánh cặp cảm biến X+/X- và Y+/Y- để điều khiển motor di chuyển về hướng sáng hơn.
    - Enable/Disable qua web interface.
    - Tốc độ tỷ lệ với sự khác biệt ánh sáng.
    - Ngưỡng: 100 (có thể điều chỉnh).
    - Giả sử giá trị analog cao hơn = ánh sáng mạnh hơn.
    - Thêm bộ lọc trung bình động và debounce để giảm nhiễu cảm biến.
    - Khi ở chế độ auto, ignore các lệnh di chuyển X/Y từ web, chỉ cho phép Z.
  - Thêm cấu hình WiFi qua web: Nhập SSID/Pass mới, lưu Preferences và restart để kết nối.

  Lưu ý: Cần cài thư viện FastAccelStepper qua Arduino Library Manager hoặc từ GitHub: https://github.com/gin66/FastAccelStepper
  - Sửa lỗi khựng giật khi điều khiển nút ↗ + Z: Giảm acceleration xuống 1000, tăng delay loop lên 250ms, thêm độ trễ 5ms giữa các lệnh trong handleMoveMulti, giảm speedHz mặc định xuống 800.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <FastAccelStepper.h>

Preferences preferences;
WebServer server(80);

// GPIO mapping cho ESP32-S3
#define X_STEP 36
#define X_DIR  37
#define Y_STEP 38
#define Y_DIR  39
#define Z_STEP 40
#define Z_DIR  41
#define EN_PIN -1   // set >=0 nếu muốn điều khiển ENABLE

// Pins cho cảm biến ánh sáng (ADC pins trên ESP32-S3)
#define LIGHT_XP 4  // Cảm biến X+
#define LIGHT_XM 5  // Cảm biến X-
#define LIGHT_YP 6  // Cảm biến Y+
#define LIGHT_YM 15 // Cảm biến Y-

// Steps per revolution (tuỳ motor và microstep của driver A4988)
const int stepsPerRev = 200; // Điều chỉnh nếu dùng microstep (VD: 200 * 8 = 1600 cho 1/8)

// Ngưỡng khác biệt ánh sáng để kích hoạt di chuyển
const int lightThreshold = 800;
// Tốc độ min/max cho auto mode (steps/s)
const uint32_t minSpeedHz = 200;
const uint32_t maxSpeedHz = 2000;

// Số mẫu cho bộ lọc trung bình động
const int sampleSize = 5;
// Độ trễ debounce (ms)
const unsigned long debounceDelay = 500;

// Offset cho YM để cân bằng (chỉnh thủ công sau khi test Serial Monitor)
//const int offsetYM = 2500;  

// Khởi tạo FastAccelStepperEngine
FastAccelStepperEngine engine = FastAccelStepperEngine();

// Stepper instances
FastAccelStepper *stepperX = NULL;
FastAccelStepper *stepperY = NULL;
FastAccelStepper *stepperZ = NULL;

// WiFi preferences
String stored_ssid = "";
String stored_pass = "";

// Biến cho auto mode
bool autoMode = false;

// Mảng lưu giá trị cảm biến để tính trung bình động
int lightXPBuffer[sampleSize];
int lightXMBuffer[sampleSize];
int lightYPBuffer[sampleSize];
int lightYMBuffer[sampleSize];
int bufferIndex = 0;
bool bufferFull = false;

// Biến lưu giá trị trung bình
int lightXPValue = 0;
int lightXMValue = 0;
int lightYPValue = 0;
int lightYMValue = 0;

// Biến debounce
unsigned long lastMoveTimeX = 0;
unsigned long lastMoveTimeY = 0;

// ---------- HTML giao diện ----------
const char index_html[] PROGMEM = R"rawliteral(
<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32 CNC Control - Multi-Axis & Diagonal</title>
<style>
  body{font-family:Arial;background:#222;color:#fff;text-align:center;padding:18px}
  .btn{width:72px;height:72px;margin:6px;font-size:28px;border-radius:12px;border:none;background:#444;color:#fff;cursor:pointer}
  .btn:active{background:#666}
  .row{display:flex;justify-content:center;align-items:center}
  .controls{margin-top:12px}
  small{color:#ccc}
  .footer{margin-top:14px;font-size:13px;color:#bbb}
  .slider{width:80%;margin:18px}
  .dpad{display:grid;grid-template-columns:repeat(3,80px);gap:6px;justify-content:center}
  .col{display:flex;flex-direction:column;justify-content:center;align-items:center}
  .multi-controls{margin-top:20px;padding:10px;background:#333;border-radius:8px}
  .checkbox-group{display:flex;justify-content:center;margin:10px}
  input[type="checkbox"]{margin:5px}
  .multi-btn{width:100px;height:40px;margin:5px;font-size:16px}
  .auto-toggle{margin-top:20px;}
  .auto-btn{width:150px;height:50px;font-size:18px;background:#555;}
  .sensor-data{margin-top:20px;padding:10px;background:#333;border-radius:8px;}
  .wifi-config{margin-top:20px;padding:10px;background:#333;border-radius:8px;}
  input[type="text"], input[type="password"]{width:200px;margin:5px;padding:5px;}
</style>
<script>
  let lastRequestTime = 0;
  const debounceDelay = 100; // Debounce 100ms để ổn định

  async function send(path) { 
    const now = Date.now();
    if (now - lastRequestTime < debounceDelay) return;
    lastRequestTime = now;
    try {
      const r = await fetch(path, { timeout: 5000 });
      return await r.text();
    } catch(e) {
      console.error("Request error:", e);
      return "ERR";
    }
  }
  function clickMove(axis, dir) { send(`/move?axis=${axis}&dir=${dir}`); }
  function clickDiagonal(xDir, yDir) { send(`/move_multi?axes=X,Y&dir=${xDir},${yDir}`); }

  function addListeners(id, axis, dir) {
    const el = document.getElementById(id);
    el.addEventListener('click', () => clickMove(axis, dir));
    el.addEventListener('touchstart', (e) => { e.preventDefault(); clickMove(axis, dir); });
  }

  function addDiagonalListeners(id, xDir, yDir) {
    const el = document.getElementById(id);
    el.addEventListener('click', () => clickDiagonal(xDir, yDir));
    el.addEventListener('touchstart', (e) => { e.preventDefault(); clickDiagonal(xDir, yDir); });
  }

  function getSelectedAxes() {
    let axes = [];
    if (document.getElementById('chkX').checked) axes.push('X');
    if (document.getElementById('chkY').checked) axes.push('Y');
    if (document.getElementById('chkZ').checked) axes.push('Z');
    return axes;
  }

  async function multiMove(dir) {
    const axes = getSelectedAxes();
    if (axes.length === 0) { alert('Chọn ít nhất một trục!'); return; }
    send(`/move_multi?axes=${axes.join(',')}&dir=${dir}`);
  }

  async function toggleAuto() {
    const txt = await send('/toggle_auto');
    document.getElementById('autoStatus').innerText = txt;
  }

  async function updateSensorData() {
    const data = await send('/sensor_data');
    if (data !== "ERR") {
      const [xp, xm, yp, ym] = data.split(',').map(Number);
      document.getElementById('lightXP').innerText = xp;
      document.getElementById('lightXM').innerText = xm;
      document.getElementById('lightYP').innerText = yp;
      document.getElementById('lightYM').innerText = ym;
    }
  }

  async function saveWiFi() {
    const ssid = document.getElementById('ssid').value;
    const pass = document.getElementById('pass').value;
    if (!ssid) { alert('Nhập SSID!'); return; }
    const txt = await send(`/setwifi?ssid=${encodeURIComponent(ssid)}&pass=${encodeURIComponent(pass)}`);
    alert(txt);
  }

  async function resetWiFi() {
    if (confirm('Xóa cấu hình WiFi và khởi động lại?')) {
      const txt = await send('/reset_wifi');
      alert(txt);
    }
  }

  window.onload = function() {
    addListeners('btnUp', 'Y', 1);
    addListeners('btnDown', 'Y', -1);
    addListeners('btnLeft', 'X', -1);
    addListeners('btnRight', 'X', 1);
    addListeners('btnZup', 'Z', 1);
    addListeners('btnZdown', 'Z', -1);
    addDiagonalListeners('btnUpRight', 1, 1); // ↗
    addDiagonalListeners('btnDownRight', 1, -1); // ↘
    addDiagonalListeners('btnDownLeft', -1, -1); // ↙
    addDiagonalListeners('btnUpLeft', -1, 1); // ↖
    document.getElementById('stopAll').addEventListener('click', () => send('/stop_all'));
    toggleAuto(); // Load initial status
    setInterval(updateSensorData, 500); // Cập nhật cảm biến mỗi 500ms
  }

  async function updateSpeed(val) {
    document.getElementById("speedVal").innerText = val;
    const txt = await send(`/setspeed?value=${val}`);
    document.getElementById("speedReal").innerText = txt;
  }
  async function updateSteps(val) {
    document.getElementById("stepsVal").innerText = val;
    const txt = await send(`/setsteps?value=${val}`);
    console.log("Set steps response:", txt);
  }
</script>
</head>
<body>
  <h2>ESP32-S3 CNC Control - Multi-Axis & Diagonal</h2>
  <div class="dpad">
    <button id="btnUpLeft" class="btn">↖</button>
    <button id="btnUp" class="btn">▲</button>
    <button id="btnUpRight" class="btn">↗</button>
    <button id="btnLeft" class="btn">◄</button>
    <button id="stopAll" class="btn">⛔</button>
    <button id="btnRight" class="btn">►</button>
    <button id="btnDownLeft" class="btn">↙</button>
    <button id="btnDown" class="btn">▼</button>
    <button id="btnDownRight" class="btn">↘</button>
  </div>
  <div class="col">
    <button id="btnZup" class="btn">Z▲</button>
    <button id="btnZdown" class="btn">Z▼</button>
  </div>
  <div class="multi-controls">
    <h3>Multi-Axis Control</h3>
    <div class="checkbox-group">
      <label><input type="checkbox" id="chkX"> X</label>
      <label><input type="checkbox" id="chkY"> Y</label>
      <label><input type="checkbox" id="chkZ"> Z</label>
    </div>
    <div>
      <button class="multi-btn" onclick="multiMove(1)">Move Forward</button>
      <button class="multi-btn" onclick="multiMove(-1)">Move Backward</button>
    </div>
  </div>
  <div>
    <label>Speed (steps/s):</label><br>
    <input type="range" min="200" max="2000" value="800" step="50" class="slider" id="speed" oninput="updateSpeed(this.value)">
    <div>Slider: <span id="speedVal">800</span></div>
    <div>Real speed: <span id="speedReal">800</span> steps/s</div>
  </div>
  <div>
    <label>Steps (revolutions):</label><br>
    <input type="range" min="1" max="20" value="1" step="1" class="slider" id="steps" oninput="updateSteps(this.value)">
    <div>Selected: <span id="stepsVal">1</span> rev</div>
  </div>
  <div class="auto-toggle">
    <button class="auto-btn" onclick="toggleAuto()">Toggle Auto Light Tracking</button>
    <div>Status: <span id="autoStatus">OFF</span></div>
  </div>
  <div class="sensor-data">
    <h3>Light Sensor Values</h3>
    <p>X+: <span id="lightXP">0</span></p>
    <p>X-: <span id="lightXM">0</span></p>
    <p>Y+: <span id="lightYP">0</span></p>
    <p>Y-: <span id="lightYM">0</span></p>
  </div>
  <div class="wifi-config">
    <h3>WiFi Configuration</h3>
    <input type="text" id="ssid" placeholder="WiFi SSID">
    <input type="password" id="pass" placeholder="WiFi Password">
    <button onclick="saveWiFi()">Save & Reboot</button>
    <button onclick="resetWiFi()">Reset WiFi</button>
  </div>
</body>
</html>
)rawliteral";

// ---------- Handlers ----------
long stepsSetting = stepsPerRev; // Biến toàn cục cho số bước
uint32_t speedHz = 800; // Steps per second ban đầu (giảm để tránh giật)

void handleRoot() { server.send_P(200, "text/html", index_html); }

void handleMove() {
  if (!server.hasArg("axis") || !server.hasArg("dir")) { server.send(400, "text/plain", "Missing axis/dir"); return; }
  String axis = server.arg("axis");
  int dir = server.arg("dir").toInt();
  
  if (autoMode && (axis == "X" || axis == "Y")) {
    server.send(200, "text/plain", "Ignored: X/Y controlled by auto mode");
    return;
  }

  FastAccelStepper *stepper = NULL;
  if (axis == "X") stepper = stepperX;
  else if (axis == "Y") stepper = stepperY;
  else if (axis == "Z") stepper = stepperZ;
  
  if (stepper) {
    stepper->forceStopAndNewPosition(0); // Dừng hoàn toàn và reset vị trí
    stepper->setSpeedInHz(speedHz);
    stepper->setAcceleration(1000); // Giảm để tránh giật khi điều khiển đồng thời
    long steps = dir * stepsSetting;
    stepper->move(steps);
    Serial.println("Move " + axis + ", dir: " + String(dir) + ", steps: " + String(steps) + ", running: " + String(stepper->isRunning()));
  }
  server.send(200, "text/plain", "move " + axis);
}

void handleMoveMulti() {
  if (!server.hasArg("axes") || !server.hasArg("dir")) { server.send(400, "text/plain", "Missing axes/dir"); return; }
  String axesStr = server.arg("axes");
  String dirStr = server.arg("dir");
  
  // Parse axes
  std::vector<String> axes;
  int pos = 0;
  while (pos < axesStr.length()) {
    int comma = axesStr.indexOf(',', pos);
    if (comma == -1) comma = axesStr.length();
    axes.push_back(axesStr.substring(pos, comma));
    pos = comma + 1;
  }
  
  // Parse directions
  std::vector<int> dirs;
  pos = 0;
  while (pos < dirStr.length()) {
    int comma = dirStr.indexOf(',', pos);
    if (comma == -1) comma = dirStr.length();
    dirs.push_back(dirStr.substring(pos, comma).toInt());
    pos = comma + 1;
  }
  
  // Ensure number of directions matches number of axes
  if (dirs.size() < axes.size()) {
    for (size_t i = dirs.size(); i < axes.size(); i++) dirs.push_back(dirs[0]);
  }
  
  bool hasIgnored = false;
  for (size_t i = 0; i < axes.size(); i++) {
    String axis = axes[i];
    if (autoMode && (axis == "X" || axis == "Y")) {
      hasIgnored = true;
      continue;
    }
    int dir = dirs[i];
    FastAccelStepper *stepper = NULL;
    if (axis == "X") stepper = stepperX;
    else if (axis == "Y") stepper = stepperY;
    else if (axis == "Z") stepper = stepperZ;
    
    if (stepper) {
      stepper->forceStopAndNewPosition(0); // Dừng hoàn toàn và reset vị trí
      stepper->setSpeedInHz(speedHz);
      stepper->setAcceleration(1000); // Giảm để tránh giật
      long steps = dir * stepsSetting;
      stepper->move(steps);
      Serial.println("Move multi " + axis + ", dir: " + String(dir) + ", steps: " + String(steps) + ", running: " + String(stepper->isRunning()));
      delay(5); // Thêm độ trễ nhỏ để đồng bộ hóa
    }
  }
  String response = "move multi: " + axesStr;
  if (hasIgnored) response += " (X/Y ignored in auto mode)";
  server.send(200, "text/plain", response);
}

void handleStopAll() {
  if (stepperX) {
    stepperX->forceStopAndNewPosition(0);
    Serial.println("Stopped X, running: " + String(stepperX->isRunning()));
  }
  if (stepperY) {
    stepperY->forceStopAndNewPosition(0);
    Serial.println("Stopped Y, running: " + String(stepperY->isRunning()));
  }
  if (stepperZ) {
    stepperZ->forceStopAndNewPosition(0);
    Serial.println("Stopped Z, running: " + String(stepperZ->isRunning()));
  }
  Serial.println("Stop all axes");
  server.send(200, "text/plain", "all stopped");
}

void handleSetSpeed() {
  int val = server.arg("value").toInt();
  speedHz = map(constrain(val, 200, 2000), 200, 2000, 200, 2000); // Kéo phải tăng tốc độ
  Serial.println("Set speed: " + String(speedHz) + " Hz");
  // Cập nhật tốc độ cho các stepper đang chạy
  if (stepperX && stepperX->isRunning()) stepperX->setSpeedInHz(speedHz);
  if (stepperY && stepperY->isRunning()) stepperY->setSpeedInHz(speedHz);
  if (stepperZ && stepperZ->isRunning()) stepperZ->setSpeedInHz(speedHz);
  server.send(200, "text/plain", String(speedHz) + " steps/s");
}

void handleSetSteps() {
  int revs = server.arg("value").toInt();
  if (revs < 1) revs = 1; if (revs > 20) revs = 20;
  stepsSetting = revs * stepsPerRev;
  Serial.println("Set steps: " + String(stepsSetting) + " (" + String(revs) + " revs)");
  server.send(200, "text/plain", String(revs) + " revs");
}

void handleToggleAuto() {
  autoMode = !autoMode;
  if (!autoMode) {
    if (stepperX) stepperX->forceStopAndNewPosition(0);
    if (stepperY) stepperY->forceStopAndNewPosition(0);
    Serial.println("Auto mode off, stopped X/Y");
  }
  String status = autoMode ? "ON" : "OFF";
  Serial.println("Auto mode: " + status);
  server.send(200, "text/plain", status);
}

void handleSensorData() {
  String data = String(lightXPValue) + "," + String(lightXMValue) + "," + String(lightYPValue) + "," + String(lightYMValue);
  server.send(200, "text/plain", data);
}

void handleSetWiFi() {
  if (!server.hasArg("ssid") || !server.hasArg("pass")) {
    server.send(400, "text/plain", "Missing ssid/pass");
    return;
  }
  String newSSID = server.arg("ssid");
  String newPass = server.arg("pass");
  
  preferences.begin("wifi", false);
  preferences.putString("ssid", newSSID);
  preferences.putString("pass", newPass);
  preferences.end();
  
  Serial.println("WiFi saved: " + newSSID + ", rebooting...");
  server.send(200, "text/plain", "WiFi saved. Rebooting...");
  delay(1000);
  ESP.restart();
}

void handleResetWiFi() {
  preferences.begin("wifi", false);
  preferences.clear();
  preferences.end();
  Serial.println("WiFi reset, rebooting...");
  server.send(200, "text/plain", "WiFi reset. Rebooting...");
  delay(1000);
  ESP.restart();
}

// ---------- WiFi ----------
void tryConnectWiFi() {
  preferences.begin("wifi", true);
  stored_ssid = preferences.getString("ssid", "");
  stored_pass = preferences.getString("pass", "");
  preferences.end();

  if (stored_ssid.length() > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(stored_ssid.c_str(), stored_pass.c_str());
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) { delay(500); Serial.print("."); }
  }
  if (WiFi.status() == WL_CONNECTED) Serial.println("\n✅ Connected! IP: " + WiFi.localIP().toString());
  else {
    WiFi.mode(WIFI_AP);
    WiFi.softAP("ESP32_Config", "12345678");
    Serial.println("\n⚠️ AP mode IP: " + WiFi.softAPIP().toString());
  }
}

// Tính trung bình động
int calculateAverage(int *buffer, bool &full) {
  long sum = 0;
  int count = full ? sampleSize : bufferIndex;
  for (int i = 0; i < count; i++) {
    sum += buffer[i];
  }
  return count > 0 ? sum / count : 0;
}

// ---------- Setup ----------
void setup() {
  Serial.begin(115200);
  
  pinMode(X_STEP, OUTPUT); pinMode(X_DIR, OUTPUT);
  pinMode(Y_STEP, OUTPUT); pinMode(Y_DIR, OUTPUT);
  pinMode(Z_STEP, OUTPUT); pinMode(Z_DIR, OUTPUT);
  if (EN_PIN >= 0) { pinMode(EN_PIN, OUTPUT); digitalWrite(EN_PIN, LOW); } // Enable drivers nếu có

  // Cấu hình pins cảm biến ánh sáng (analog input)
  pinMode(LIGHT_XP, INPUT);
  pinMode(LIGHT_XM, INPUT);
  pinMode(LIGHT_YP, INPUT);
  pinMode(LIGHT_YM, INPUT);

  // Khởi tạo buffer
  for (int i = 0; i < sampleSize; i++) {
    lightXPBuffer[i] = 0;
    lightXMBuffer[i] = 0;
    lightYPBuffer[i] = 0;
    lightYMBuffer[i] = 0;
  }

  engine.init();

  // Khởi tạo steppers
  stepperX = engine.stepperConnectToPin(X_STEP);
  if (stepperX) {
    stepperX->setDirectionPin(X_DIR, true, 0); // Đảo polarity cho X
    stepperX->setAutoEnable(false);
  }
  
  stepperY = engine.stepperConnectToPin(Y_STEP);
  if (stepperY) {
    stepperY->setDirectionPin(Y_DIR, true, 0); // Đảo polarity cho Y
    stepperY->setAutoEnable(false);
  }
  
  stepperZ = engine.stepperConnectToPin(Z_STEP);
  if (stepperZ) {
    stepperZ->setDirectionPin(Z_DIR, false, 0);
    stepperZ->setAutoEnable(false);
  }

  tryConnectWiFi();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/move", HTTP_GET, handleMove);
  server.on("/move_multi", HTTP_GET, handleMoveMulti);
  server.on("/stop_all", HTTP_GET, handleStopAll);
  server.on("/setspeed", HTTP_GET, handleSetSpeed);
  server.on("/setsteps", HTTP_GET, handleSetSteps);
  server.on("/toggle_auto", HTTP_GET, handleToggleAuto);
  server.on("/sensor_data", HTTP_GET, handleSensorData);
  server.on("/setwifi", HTTP_GET, handleSetWiFi);
  server.on("/reset_wifi", HTTP_GET, handleResetWiFi);
  server.begin();

  Serial.println("Ready. Click to move fixed steps, multi-axis, diagonal, and speed slider (right = faster) supported! Auto light tracking and WiFi config added.");
}

void loop() {
  server.handleClient();

  if (autoMode) {
    static unsigned long lastCheck = 0;
    if (millis() - lastCheck > 200) { // Kiểm tra mỗi 100ms
      lastCheck = millis();

      // Đọc và cập nhật buffer cảm biến

      lightXPBuffer[bufferIndex] = analogRead(LIGHT_XP);
      lightXMBuffer[bufferIndex] = analogRead(LIGHT_XM);
      lightYPBuffer[bufferIndex] = analogRead(LIGHT_YP);
      lightYMBuffer[bufferIndex] = analogRead(LIGHT_YM);

      // lightXPBuffer[bufferIndex] = analogRead(LIGHT_XP);
      // lightXMBuffer[bufferIndex] = analogRead(LIGHT_XM);
      // lightYPBuffer[bufferIndex] = analogRead(LIGHT_YP);
      // lightYMBuffer[bufferIndex] = analogRead(LIGHT_YM) - offsetYM; // 👉 bù trừ YM
      // if (lightYMBuffer[bufferIndex] < 0) lightYMBuffer[bufferIndex] = 0; // tránh âm


      // Tăng index và kiểm tra buffer đầy
      bufferIndex = (bufferIndex + 1) % sampleSize;
      if (bufferIndex == 0) bufferFull = true;

      // Tính trung bình động
      lightXPValue = calculateAverage(lightXPBuffer, bufferFull);
      lightXMValue = calculateAverage(lightXMBuffer, bufferFull);
      lightYPValue = calculateAverage(lightYPBuffer, bufferFull);
      lightYMValue = calculateAverage(lightYMBuffer, bufferFull);

      int diffX = lightXPValue - lightXMValue; // Nếu diffX > 0, X+ sáng hơn -> di chuyển về X+ (dir 1)
      int diffY = lightYPValue - lightYMValue; // Nếu diffY > 0, Y+ sáng hơn -> di chuyển về Y+ (dir 1)

      // Kiểm tra và điều khiển trục X với debounce
      if (abs(diffX) > lightThreshold) {
        if (millis() - lastMoveTimeX > debounceDelay) {
          stepperX->setSpeedInHz(speedHz);   // dùng speed slider
          stepperX->setAcceleration(1000);
          if (diffX > 0) {
            stepperX->runForward();
          } else {
            stepperX->runBackward();
          }
          lastMoveTimeX = millis();
          Serial.printf("Auto X: diff=%d, speed=%u, dir=%d, running=%d\n", diffX, (diffX > 0 ? 1 : -1), stepperX->isRunning());
        }
      } else {
        if (stepperX->isRunning()) stepperX->forceStopAndNewPosition(0);
      }

      // Kiểm tra và điều khiển trục Y với debounce
      if (abs(diffY) > lightThreshold) {
        if (millis() - lastMoveTimeY > debounceDelay) {
          stepperY->setSpeedInHz(speedHz);   // lấy tốc độ từ slider
          stepperY->setAcceleration(1000);
          if (diffY > 0) {
            stepperY->runForward();
          } else {
            stepperY->runBackward();
          }
          lastMoveTimeY = millis();
          Serial.printf("Auto Y: diff=%d, speed=%u, dir=%d, running=%d\n", diffY, (diffY > 0 ? 1 : -1), stepperY->isRunning());
        }
      } else {
        if (stepperY->isRunning()) stepperY->forceStopAndNewPosition(0);
      }
      // In trạng thái cảm biến ra Serial
      Serial.printf("Light Sensors: XP=%d, XM=%d, YP=%d, YM=%d\n", lightXPValue, lightXMValue, lightYPValue, lightYMValue);
      //Serial.printf("Light Sensors: XP=%d, XM=%d, YP=%d, YM(raw=%d, adj=%d)\n",lightXPValue, lightXMValue, lightYPValue,analogRead(LIGHT_YM), lightYMValue);

    }
  }

  delay(100); // Tăng delay để giảm tải CPU
}