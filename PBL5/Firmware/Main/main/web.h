#pragma once
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include "step.h"
#include "ldr.h"
#include "mpu6050.h" 
#include "ntc.h"

// Globals
extern WebServer server;
extern Preferences preferences;
extern String stored_ssid;
extern String stored_pass;
extern long stepsSetting;
extern uint32_t speedHz;
extern bool autoMode;

extern const char index_html[] PROGMEM = R"rawliteral(
<!doctype html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>ESP32 CNC Control</title>
  <script src="https://cdn.jsdelivr.net/npm/three@0.153.0/build/three.min.js"></script>
  <script>
let axesScene, axesCamera, axesRenderer, axesHelper;
let labelX, labelY, labelZ;

function createAxisLabel(text, color) {
  const canvas = document.createElement("canvas");
  const ctx = canvas.getContext("2d");
  ctx.font = "Bold 36px Arial";
  ctx.fillStyle = color;
  ctx.fillText(text, 10, 40);

  const texture = new THREE.CanvasTexture(canvas);
  const material = new THREE.SpriteMaterial({ map: texture, transparent: true });
  const sprite = new THREE.Sprite(material);
  sprite.scale.set(0.5, 0.5, 1);
  return sprite;
}

function init3D() {
  scene = new THREE.Scene();
  camera = new THREE.PerspectiveCamera(45, window.innerWidth / 400, 0.1, 1000);
  renderer = new THREE.WebGLRenderer({antialias:true});
  const viewer = document.getElementById("viewer3d");
  renderer.setSize(viewer.clientWidth, viewer.clientHeight);
  viewer.appendChild(renderer.domElement);


  const geometry = new THREE.BoxGeometry(3, 2, 0.1);
  const material = new THREE.MeshPhongMaterial({ color: 0x0077ff });
  cube = new THREE.Mesh(geometry, material);
  scene.add(cube);

  const gridHelper = new THREE.GridHelper(20, 20);
  scene.add(gridHelper);

  const light = new THREE.DirectionalLight(0xffffff, 1);
  light.position.set(5, 5, 5).normalize();
  scene.add(light);

  camera.position.set(3, 3, 4);
  camera.lookAt(0, 0, 0);

  // === Mini Scene hệ trục ===
  axesScene = new THREE.Scene();
  axesCamera = new THREE.PerspectiveCamera(50, 1, 0.1, 10);
  axesCamera.position.z = 3;

  // Hệ trục helper
  axesHelper = new THREE.AxesHelper(1.5);
  axesHelper.material.linewidth = 3;  // làm đậm
  axesScene.add(axesHelper);

  // Thêm nhãn
  labelX = createAxisLabel("X", "red");
  labelX.position.set(1.8, 0, 0);
  axesScene.add(labelX);

  labelY = createAxisLabel("Y", "green");
  labelY.position.set(0, 1.8, 0);
  axesScene.add(labelY);

  labelZ = createAxisLabel("Z", "blue");
  labelZ.position.set(0, 0, 1.8);
  axesScene.add(labelZ);

  animate();

  window.addEventListener('resize', () => {
    const viewer = document.getElementById("viewer3d");
    camera.aspect = viewer.clientWidth / viewer.clientHeight;
    camera.updateProjectionMatrix();
    renderer.setSize(viewer.clientWidth, viewer.clientHeight);
  });
}

function animate() {
  requestAnimationFrame(animate);

  // Render scene chính
  renderer.setViewport(0, 0, renderer.domElement.width, renderer.domElement.height);
  renderer.setScissor(0, 0, renderer.domElement.width, renderer.domElement.height);
  renderer.setScissorTest(true);
  renderer.render(scene, camera);

  // Hệ trục nhỏ: copy quaternion từ cube
  axesHelper.quaternion.copy(cube.quaternion);
  labelX.quaternion.copy(cube.quaternion);
  labelY.quaternion.copy(cube.quaternion);
  labelZ.quaternion.copy(cube.quaternion);

  // Render ở góc trái dưới
  const size = 120;
  renderer.clearDepth();
  renderer.setViewport(10, 10, size, size);
  renderer.setScissor(10, 10, size, size);
  renderer.setScissorTest(true);
  renderer.render(axesScene, axesCamera);

  renderer.setScissorTest(false);
}

async function updateOrientation() {
  try {
    const res = await fetch('/orientation');
    const data = await res.json();
    // Chuyển độ sang radian
    cube.rotation.x = data.pitch * Math.PI / 180;
    cube.rotation.y = data.yaw   * Math.PI / 180;
    cube.rotation.z = data.roll  * Math.PI / 180;
  } catch(e) { console.error(e); }
}
</script>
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

  function updateNTC() {
    fetch('/ntc')
      .then(response => response.text())
      .then(temp => {
        document.getElementById("ntcTemp").innerText = temp;
      });
  }

  setInterval(updateNTC, 2000);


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

    init3D();
    setInterval(updateOrientation, 100);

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
  <style>
  body {
    font-family: Arial;
    background: #222;
    color: #fff;
    padding: 20px;
    margin: 0;
  }
  h2 {
    text-align: center;
    margin-bottom: 20px;

  }

  .grid-container {
    display: grid;
    grid-template-columns: 1fr 1fr;
    grid-gap: 20px;
  }

  .card {
    background: #333;
    border-radius: 8px;
    padding: 15px;
    text-align: center;
  }

  #viewer3d {
    width: 100%;
    max-width: 500px;   /* Giới hạn chiều rộng tối đa */
    height: 400px;      /* Cố định chiều cao */
    margin: 0 auto;     /* Căn giữa */
  }

  .btn {
    width: 72px; height: 72px; margin: 6px; font-size: 28px;
    border-radius: 12px; border: none; background: #444; color: #fff; cursor: pointer;
  }

  .btn:active { background: #666; }
  .dpad { display: grid; grid-template-columns: repeat(3,80px); gap: 6px; justify-content: center; }
  .slider { width: 80%; margin: 18px; }
  .control-grid {
    display: flex;
    justify-content: center;
    align-items: center;
    gap: 20px; /* khoảng cách giữa Dpad và cột Z */
  }

  .z-controls {
    display: flex;
    flex-direction: column;
    gap: 15px;
  }

  .sensor-grid {
    display: grid;
    grid-template-columns: 1fr 1fr;   
    gap: 20px;                        
    margin-top: 0px;
    align-items: stretch;
  }

  .light-sensor {
    background: #2a2a2a;
    border-radius: 6px;
    padding: 10px;
    display: flex;
    flex-direction: column;
    justify-content: center; /* canh giữa theo chiều dọc */
    align-items: center;     /* canh giữa theo chiều ngang */
  }

  .temp-sensor {
    background: #2a2a2a;
    border-radius: 6px;
    padding: 10px 20px;
    font-weight: bold;
    display: inline-block;
    text-align: center;
    align-items: center;
  }

  .light-sensor h4, .temp-sensor h4 {
    margin: 0 0 10px 0;
    font-size: 1.5em;
    font-weight: bold;
  }

  .light-sensor p {
    font-size: 1.2em;
    text-align: center;
    display: flex;
    align-items: center; /* icon + chữ thẳng hàng */
  }

  .temp-sensor p  {
    font-size: 1.2em;
    text-align: center;
    display: flex;
    align-items: center; /* icon + chữ thẳng hàng */
  }

</style>

<body>
  <h2>Tracking solar</h2>

  <div class="grid-container">
    <!-- Ô 1: 3D -->
    <div class="card">
      <h3>3D Orientation</h3>
      <div id="viewer3d"></div>
    </div>

    <!-- Ô 2: Sensor -->
    <div class="card">
      <h3>Data</h3>
      <div class="sensor-grid">
        <div class="light-sensor">
          <h4>Light Sensor</h4>
          <p>X+: <span id="lightXP">0</span></p>
          <p>X-: <span id="lightXM">0</span></p>
          <p>Y+: <span id="lightYP">0</span></p>
          <p>Y-: <span id="lightYM">0</span></p>
        </div>
        <div class="temp-sensor">
          <h4>Status</h4>
          <p>🌡Temp: <span id="ntcTemp">0.0</span> °C</p>
          <p>🌧 Rain: <span id="rainVal">0</span></p>
          <p>🚰 Pump: <span id="pumpStatus">OFF</span></p>
          <p>💨 Fogger: <span id="foggerStatus">OFF</span></p>
          <p>⚙️ Motor: <span id="motorStatus">STOP</span></p>
        </div>
      </div>
    </div>

    <!-- Ô 3: Control -->
    <div class="card">
      <h3>Control & Settings</h3>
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
      <!-- Cột nút Z -->
      <div class="z-controls">
        <button id="btnZup" class="btn zbtn">Z+</button>
        <button id="btnZdown" class="btn zbtn">Z-</button>
      </div>
      <div>
        <label>Speed (steps/s):</label><br>
        <input type="range" min="200" max="2000" value="800" step="50"
               class="slider" id="speed" oninput="updateSpeed(this.value)">
        <div>Speed: <span id="speedVal">800</span></div>
      </div>
      <div>
        <label>Steps (rev):</label><br>
        <input type="range" min="1" max="20" value="1" step="1"
               class="slider" id="steps" oninput="updateSteps(this.value)">
        <div>Steps: <span id="stepsVal">1</span></div>
      </div>
      <button onclick="toggleAuto()">Toggle Auto</button>
      <div>Status: <span id="autoStatus">OFF</span></div>
    </div>

    <!-- Ô 4: WiFi -->
    <div class="card">
      <h3>WiFi Setup</h3>
      <input type="text" id="ssid" placeholder="WiFi SSID"><br>
      <input type="password" id="pass" placeholder="WiFi Password"><br>
      <button onclick="saveWiFi()">Save & Reboot</button>
      <button onclick="resetWiFi()">Reset WiFi</button>
    </div>
  </div>
</body>
</body>
</html>
)rawliteral";


// ---------- Handlers ----------
inline void handleRoot() { server.send_P(200, "text/html", index_html); }

inline void handleMove() {
  if (!server.hasArg("axis") || !server.hasArg("dir")) {
    server.send(400, "text/plain", "Missing axis/dir"); return;
  }
  String axis = server.arg("axis");
  int dir = server.arg("dir").toInt();

  if (autoMode && (axis == "X" || axis == "Y")) {
    server.send(200, "text/plain", "Ignored: X/Y controlled by auto mode");
    return;
  }

  step_move(axis[0], dir, stepsSetting, speedHz);
  server.send(200, "text/plain", "move " + axis);
}

inline void handleMoveMulti() {
  if (!server.hasArg("axes") || !server.hasArg("dir")) {
    server.send(400, "text/plain", "Missing axes/dir"); return;
  }
  String axesStr = server.arg("axes");
  String dirStr = server.arg("dir");

  int dir = dirStr.toInt();
  for (size_t i = 0; i < axesStr.length(); i += 2) {
    char axis = axesStr[i];
    if (autoMode && (axis == 'X' || axis == 'Y')) continue;
    step_move(axis, dir, stepsSetting, speedHz);
    delay(5);
  }
  server.send(200, "text/plain", "move multi " + axesStr);
}

inline void handleStopAll() { step_stopAll(); server.send(200, "text/plain", "all stopped"); }

inline void handleSetSpeed() {
  int val = server.arg("value").toInt();
  speedHz = constrain(val, 200, 2000);
  server.send(200, "text/plain", String(speedHz));
}

inline void handleSetSteps() {
  int revs = server.arg("value").toInt();
  stepsSetting = constrain(revs, 1, 20) * stepsPerRev;
  server.send(200, "text/plain", String(stepsSetting));
}

inline void handleToggleAuto() {
  autoMode = !autoMode;
  if (!autoMode) step_stopAll();
  String status = autoMode ? "ON" : "OFF";
  server.send(200, "text/plain", status);
}

inline void handleSensorData() {
  String data = String(lightXPValue) + "," + String(lightXMValue) + "," +
                String(lightYPValue) + "," + String(lightYMValue);
  server.send(200, "text/plain", data);
}

inline void handleSetWiFi() {
  if (!server.hasArg("ssid") || !server.hasArg("pass")) {
    server.send(400, "text/plain", "Missing ssid/pass"); return;
  }
  preferences.begin("wifi", false);
  preferences.putString("ssid", server.arg("ssid"));
  preferences.putString("pass", server.arg("pass"));
  preferences.end();
  server.send(200, "text/plain", "WiFi saved. Rebooting...");
  delay(1000); ESP.restart();
}

inline void handleResetWiFi() {
  preferences.begin("wifi", false);
  preferences.clear();
  preferences.end();
  server.send(200, "text/plain", "WiFi reset. Rebooting...");
  delay(1000); ESP.restart();
}

inline void tryConnectWiFi() {
  preferences.begin("wifi", true);
  stored_ssid = preferences.getString("ssid", "");
  stored_pass = preferences.getString("pass", "");
  preferences.end();

  if (stored_ssid.length() > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(stored_ssid.c_str(), stored_pass.c_str());
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 10000) {
      delay(500); Serial.print(".");
    }
  }
  if (WiFi.status() == WL_CONNECTED)
    Serial.println("\n✅ Connected! IP: " + WiFi.localIP().toString());
  else {
    WiFi.mode(WIFI_AP);
    WiFi.softAP("ESP32_Config", "12345678");
    Serial.println("\n⚠️ AP mode IP: " + WiFi.softAPIP().toString());
  }
}

inline void handleOrientation() {
  String data = "{\"pitch\":" + String(pitch,1) +
                ",\"roll\":" + String(roll,1) +
                ",\"yaw\":" + String(yaw,1) + "}";
  server.send(200, "application/json", data);
}

inline void handleNTC() {
  ntc_update();
  server.send(200, "text/plain", String(ntcTempC, 1));  // trả về °C với 1 chữ số thập phân
}


inline void web_init(WebServer &server, Preferences &preferences) {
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
  server.on("/orientation", HTTP_GET, handleOrientation);
  server.on("/ntc", HTTP_GET, handleNTC);
}
