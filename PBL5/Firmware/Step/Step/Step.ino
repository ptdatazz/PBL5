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

  Lưu ý: Cần cài thư viện FastAccelStepper qua Arduino Library Manager hoặc từ GitHub: https://github.com/gin66/FastAccelStepper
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

// Steps per revolution (tuỳ motor và microstep của driver A4988)
const int stepsPerRev = 200; // Điều chỉnh nếu dùng microstep (VD: 200 * 8 = 1600 cho 1/8)

// Khởi tạo FastAccelStepperEngine
FastAccelStepperEngine engine = FastAccelStepperEngine();

// Stepper instances
FastAccelStepper *stepperX = NULL;
FastAccelStepper *stepperY = NULL;
FastAccelStepper *stepperZ = NULL;

// WiFi preferences
String stored_ssid = "";
String stored_pass = "";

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
    <input type="range" min="200" max="2000" value="1000" step="50" class="slider" id="speed" oninput="updateSpeed(this.value)">
    <div>Slider: <span id="speedVal">1000</span></div>
    <div>Real speed: <span id="speedReal">1000</span> steps/s</div>
  </div>
  <div>
    <label>Steps (revolutions):</label><br>
    <input type="range" min="1" max="20" value="1" step="1" class="slider" id="steps" oninput="updateSteps(this.value)">
    <div>Selected: <span id="stepsVal">1</span> rev</div>
  </div>
</body>
</html>
)rawliteral";

// ---------- Handlers ----------
long stepsSetting = stepsPerRev; // Biến toàn cục cho số bước
uint32_t speedHz = 1000; // Steps per second ban đầu (điều chỉnh cho A4988)

void handleRoot() { server.send_P(200,"text/html",index_html); }

void handleMove() {
  if (!server.hasArg("axis") || !server.hasArg("dir")) { server.send(400,"text/plain","Missing axis/dir"); return; }
  String axis = server.arg("axis");
  int dir = server.arg("dir").toInt();
  
  FastAccelStepper *stepper = NULL;
  if (axis == "X") stepper = stepperX;
  else if (axis == "Y") stepper = stepperY;
  else if (axis == "Z") stepper = stepperZ;
  
  if (stepper) {
    stepper->stopMove(); // Dừng để áp dụng số bước mới
    stepper->setSpeedInHz(speedHz);
    stepper->setAcceleration(100000);
    long steps = dir * stepsSetting;
    stepper->move(steps);
    Serial.println("Move " + axis + ", dir: " + String(dir) + ", steps: " + String(steps));
  }
  server.send(200,"text/plain","move "+axis);
}

void handleMoveMulti() {
  if (!server.hasArg("axes") || !server.hasArg("dir")) { server.send(400,"text/plain","Missing axes/dir"); return; }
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
  
  for (size_t i = 0; i < axes.size(); i++) {
    String axis = axes[i];
    int dir = dirs[i];
    FastAccelStepper *stepper = NULL;
    if (axis == "X") stepper = stepperX;
    else if (axis == "Y") stepper = stepperY;
    else if (axis == "Z") stepper = stepperZ;
    
    if (stepper) {
      stepper->stopMove(); // Dừng để áp dụng số bước mới
      stepper->setSpeedInHz(speedHz);
      stepper->setAcceleration(100000);
      long steps = dir * stepsSetting;
      stepper->move(steps);
      Serial.println("Move multi " + axis + ", dir: " + String(dir) + ", steps: " + String(steps));
    }
  }
  server.send(200,"text/plain","move multi: "+axesStr);
}

void handleStopAll() {
  if (stepperX) stepperX->stopMove();
  if (stepperY) stepperY->stopMove();
  if (stepperZ) stepperZ->stopMove();
  Serial.println("Stop all axes");
  server.send(200,"text/plain","all stopped");
}

void handleSetSpeed() {
  int val = server.arg("value").toInt();
  speedHz = map(constrain(val, 200, 2000), 200, 2000, 200, 2000); // Kéo phải tăng tốc độ
  Serial.println("Set speed: " + String(speedHz) + " Hz");
  // Cập nhật tốc độ cho các stepper đang chạy
  if (stepperX && stepperX->isRunning()) stepperX->setSpeedInHz(speedHz);
  if (stepperY && stepperY->isRunning()) stepperY->setSpeedInHz(speedHz);
  if (stepperZ && stepperZ->isRunning()) stepperZ->setSpeedInHz(speedHz);
  server.send(200,"text/plain",String(speedHz)+" steps/s");
}

void handleSetSteps() {
  int revs = server.arg("value").toInt();
  if (revs < 1) revs = 1; if (revs > 20) revs = 20;
  stepsSetting = revs * stepsPerRev;
  Serial.println("Set steps: " + String(stepsSetting) + " (" + String(revs) + " revs)");
  server.send(200,"text/plain",String(revs)+" revs");
}

// ---------- WiFi ----------
void tryConnectWiFi() {
  preferences.begin("wifi", true);
  stored_ssid = preferences.getString("ssid","");
  stored_pass = preferences.getString("pass","");
  preferences.end();

  if (stored_ssid.length() > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(stored_ssid.c_str(), stored_pass.c_str());
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) { delay(500); Serial.print("."); }
  }
  if (WiFi.status() == WL_CONNECTED) Serial.println("\n✅ Connected! IP: "+WiFi.localIP().toString());
  else {
    WiFi.mode(WIFI_AP);
    WiFi.softAP("ESP32_Config","12345678");
    Serial.println("\n⚠️ AP mode IP: "+WiFi.softAPIP().toString());
  }
}

// ---------- Setup ----------
void setup() {
  Serial.begin(115200);
  
  pinMode(X_STEP, OUTPUT); pinMode(X_DIR, OUTPUT);
  pinMode(Y_STEP, OUTPUT); pinMode(Y_DIR, OUTPUT);
  pinMode(Z_STEP, OUTPUT); pinMode(Z_DIR, OUTPUT);
  if (EN_PIN >= 0) { pinMode(EN_PIN, OUTPUT); digitalWrite(EN_PIN, LOW); } // Enable drivers nếu có

  engine.init();

  // Khởi tạo steppers
  stepperX = engine.stepperConnectToPin(X_STEP);
  if (stepperX) {
    stepperX->setDirectionPin(X_DIR);
    stepperX->setAutoEnable(false);
  }
  
  stepperY = engine.stepperConnectToPin(Y_STEP);
  if (stepperY) {
    stepperY->setDirectionPin(Y_DIR);
    stepperY->setAutoEnable(false);
  }
  
  stepperZ = engine.stepperConnectToPin(Z_STEP);
  if (stepperZ) {
    stepperZ->setDirectionPin(Z_DIR);
    stepperZ->setAutoEnable(false);
  }

  tryConnectWiFi();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/move", HTTP_GET, handleMove);
  server.on("/move_multi", HTTP_GET, handleMoveMulti);
  server.on("/stop_all", HTTP_GET, handleStopAll);
  server.on("/setspeed", HTTP_GET, handleSetSpeed);
  server.on("/setsteps", HTTP_GET, handleSetSteps);
  server.begin();

  Serial.println("Ready. Click to move fixed steps, multi-axis, diagonal, and speed slider (right = faster) supported!");
}

void loop() {
  server.handleClient();
  delay(100); // Nhường CPU để WebServer ổn định
}