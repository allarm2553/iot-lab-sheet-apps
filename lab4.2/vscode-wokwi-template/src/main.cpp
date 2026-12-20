/**
 * ============================================================================
 * Lab 4.2: Embedded Web Server & Interactive IoT Dashboard (Wokwi + VS Code)
 * Board: ESP32 DevKit (IPST-WiFi Pinout Standard)
 *   - DHT22 Sensor (Wokwi): GPIO 33
 *   - Analog VR (KNOB-S):   GPIO 36 (VP)
 *   - Relay 1 (Fan):        GPIO 5
 *   - Relay 2 (Mist):       GPIO 23
 *   - Push Button (SW1):    GPIO 0 (INPUT_PULLUP, Active LOW)
 *   - Onboard Status LED:   GPIO 18
 *   - OLED SSD1306 (I2C):   SDA = GPIO 21, SCL = GPIO 22 (0x3C)
 *
 * Wokwi Dashboard Access:
 *   1. Press Play (Wokwi Simulator) in VS Code
 *   2. Open your browser at: http://localhost:8180
 * ============================================================================
 */

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>

// Hardware Pin Definitions (IPST-WiFi Standard)
#define DHTPIN         33
#define DHTTYPE        DHT22   // ใช้ DHT22 ใน Wokwi Simulator (บอร์ดจริงเปลี่ยนเป็น DHT11 ได้)
#define VR_PIN         36
#define FAN_RELAY_PIN  5
#define MIST_RELAY_PIN 23
#define BUTTON_PIN     0
#define STATUS_LED_PIN 18

#define RELAY_ACTIVE_LOW false
#if RELAY_ACTIVE_LOW
  #define RELAY_ON  LOW
  #define RELAY_OFF HIGH
#else
  #define RELAY_ON  HIGH
  #define RELAY_OFF LOW
#endif

// Wokwi Virtual Wi-Fi Credentials
const char* ssid     = "Wokwi-GUEST";
const char* password = "";

WebServer server(80);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHT dht(DHTPIN, DHTTYPE);

// System State Variables
float temperature   = 28.5;
float humidity      = 62.0;
int   vrRaw         = 2048;
float vrPercent     = 50.0;
bool  autoMode      = true;
bool  fanState      = false;
bool  mistState     = false;
float tempThreshold = 30.0;
float humThreshold  = 55.0;
bool  oledAvailable = false;

// Embedded Offline Dashboard HTML (PROGMEM Fallback when LittleFS is empty in Wokwi)
const char EMBEDDED_DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="th">
<head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32 Wokwi Web Server Dashboard (Lab 4.2)</title>
<style>
  body{font-family:system-ui,sans-serif;background:#0b1120;color:#f8fafc;margin:0;padding:1.2rem;}
  .app{max-width:960px;margin:auto;}
  .bar{display:flex;justify-content:space-between;align-items:center;background:#1e293b;padding:1rem 1.25rem;border-radius:14px;margin-bottom:1rem;border:1px solid #334155;}
  .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:1rem;margin-bottom:1rem;}
  .card{background:#1e293b;border:1px solid #334155;border-radius:14px;padding:1rem;}
  .val{font-size:2rem;font-weight:800;margin:0.4rem 0;}
  .btn{border:none;border-radius:8px;padding:0.5rem 1rem;font-weight:700;color:#fff;cursor:pointer;}
  .on{background:#10b981;} .off{background:#475569;} .auto{background:#6366f1;} .man{background:#f59e0b;}
  .row{display:flex;justify-content:space-between;align-items:center;padding:0.55rem 0;border-bottom:1px solid #334155;}
  canvas{width:100%;height:150px;background:#0f172a;border-radius:10px;}
</style>
</head>
<body>
<div class="app">
  <div class="bar">
    <div><h2 style="margin:0;color:#38bdf8;">ESP32 Web Server Dashboard</h2><small style="color:#94a3b8;">Lab 4.2 — Live Wokwi Simulation (http://localhost:8180)</small></div>
    <span id="status" style="color:#34d399;font-weight:700;">● ONLINE</span>
  </div>
  <div class="grid">
    <div class="card"><div>Temperature (DHT)</div><div class="val" id="t" style="color:#38bdf8;">--.- °C</div><small>Threshold: <span id="tth">30.0</span> °C</small></div>
    <div class="card"><div>Humidity (DHT)</div><div class="val" id="h" style="color:#c084fc;">--.- %</div><small>Threshold: &lt; <span id="hth">55.0</span> %</small></div>
    <div class="card"><div>Analog VR (GPIO 36)</div><div class="val" id="v" style="color:#fbbf24;">0 %</div><small>Raw: <span id="vr">0</span> | Heap: <span id="hp">0</span> KB</small></div>
  </div>
  <div class="grid">
    <div class="card">
      <div style="font-weight:700;margin-bottom:0.5rem;">Real-Time Trend Chart</div>
      <canvas id="ch" width="420" height="150"></canvas>
    </div>
    <div class="card">
      <div style="font-weight:700;margin-bottom:0.5rem;">Actuator Controls (POST /api/control)</div>
      <div class="row"><span>Control Mode</span><button id="bMode" class="btn auto" onclick="cmd({autoMode:!st.autoMode})">AUTO</button></div>
      <div class="row"><span>Relay 1: Fan (GPIO 5)</span><button id="bFan" class="btn off" onclick="cmd({autoMode:false,fan:!st.fan})">OFF</button></div>
      <div class="row"><span>Relay 2: Mist (GPIO 23)</span><button id="bMist" class="btn off" onclick="cmd({autoMode:false,mist:!st.mist})">OFF</button></div>
      <div style="margin-top:0.6rem;font-size:0.8rem;color:#94a3b8;">IP: <span id="ip">-</span> | RSSI: <span id="rssi">0</span> dBm | Uptime: <span id="up">0</span>s</div>
    </div>
  </div>
</div>
<script>
let st={autoMode:true,fan:false,mist:false},ht=[],hh=[];
function draw(){
  const c=document.getElementById('ch'),x=c.getContext('2d'),w=c.width,h=c.height;
  x.clearRect(0,0,w,h);
  const p=(a,m,col)=>{if(a.length<2)return;x.strokeStyle=col;x.lineWidth=2;x.beginPath();
    a.forEach((v,i)=>{const X=(i/23)*(w-16)+8,Y=h-10-(v/m)*(h-20);i?x.lineTo(X,Y):x.moveTo(X,Y);});x.stroke();};
  p(ht,50,'#38bdf8');p(hh,100,'#c084fc');
}
async function poll(){
  try{
    const d=await (await fetch('/api/dashboard')).json();
    st={autoMode:d.autoMode,fan:d.fan,mist:d.mist};
    document.getElementById('t').textContent=d.temp.toFixed(1)+' °C';
    document.getElementById('h').textContent=d.humidity.toFixed(1)+' %';
    document.getElementById('v').textContent=d.vrPercent.toFixed(0)+' %';
    document.getElementById('vr').textContent=d.vrRaw;
    document.getElementById('hp').textContent=(d.freeHeap/1024).toFixed(1);
    document.getElementById('ip').textContent=d.ip;
    document.getElementById('rssi').textContent=d.rssi;
    document.getElementById('up').textContent=d.uptimeSec;
    document.getElementById('tth').textContent=d.tempThreshold.toFixed(1);
    document.getElementById('hth').textContent=d.humThreshold.toFixed(1);
    const bm=document.getElementById('bMode');bm.textContent=d.autoMode?'AUTO':'MANUAL';bm.className='btn '+(d.autoMode?'auto':'man');
    const bf=document.getElementById('bFan');bf.textContent=d.fan?'ON':'OFF';bf.className='btn '+(d.fan?'on':'off');
    const bs=document.getElementById('bMist');bs.textContent=d.mist?'ON':'OFF';bs.className='btn '+(d.mist?'on':'off');
    ht.push(d.temp);hh.push(d.humidity);if(ht.length>24){ht.shift();hh.shift();}draw();
  }catch(e){}
}
async function cmd(body){
  await fetch('/api/control',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
  poll();
}
poll();setInterval(poll,2000);
</script>
</body></html>
)rawliteral";

void setRelay(uint8_t pin, bool state) {
  digitalWrite(pin, state ? RELAY_ON : RELAY_OFF);
}

void applyOutputs() {
  setRelay(FAN_RELAY_PIN, fanState);
  setRelay(MIST_RELAY_PIN, mistState);
  digitalWrite(STATUS_LED_PIN, (fanState || mistState) ? HIGH : LOW);
}

void updateOled(const char* note = "") {
  if (!oledAvailable) return;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.printf("LAB4.2 DASH [%s]", autoMode ? "AUTO" : "MAN");
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);
  display.setCursor(0, 14);
  display.printf("T:%.1fC  H:%.1f%%", temperature, humidity);
  display.setCursor(0, 25);
  display.printf("VR:%.0f%%  Th:%.1fC", vrPercent, tempThreshold);
  display.setCursor(0, 36);
  if (note && strlen(note) > 0) display.print(note);
  else { display.print("IP:"); display.print(WiFi.localIP()); }
  display.drawLine(0, 48, 128, 48, SSD1306_WHITE);
  display.setCursor(0, 52);
  display.printf("Fan:%s | Mist:%s", fanState ? "ON " : "OFF", mistState ? "ON" : "OFF");
  display.display();
}

void sendCors() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void handleDashboard() {
  sendCors();
  JsonDocument doc;
  doc["temp"]          = isnan(temperature) ? 0.0 : (round(temperature * 10.0) / 10.0);
  doc["humidity"]      = isnan(humidity) ? 0.0 : (round(humidity * 10.0) / 10.0);
  doc["vrRaw"]         = vrRaw;
  doc["vrPercent"]     = round(vrPercent * 10.0) / 10.0;
  doc["autoMode"]      = autoMode;
  doc["fan"]           = fanState;
  doc["mist"]          = mistState;
  doc["tempThreshold"] = tempThreshold;
  doc["humThreshold"]  = humThreshold;
  doc["ip"]            = WiFi.localIP().toString();
  doc["rssi"]          = WiFi.RSSI();
  doc["freeHeap"]      = ESP.getFreeHeap();
  doc["uptimeSec"]     = millis() / 1000;

  String jsonStr;
  serializeJson(doc, jsonStr);
  server.send(200, "application/json", jsonStr);
}

void handleControl() {
  sendCors();
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"Missing body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
    return;
  }

  if (doc["autoMode"].is<bool>())      autoMode = doc["autoMode"];
  if (doc["tempThreshold"].is<float>()) tempThreshold = doc["tempThreshold"];
  if (doc["humThreshold"].is<float>())  humThreshold = doc["humThreshold"];
  if (!autoMode) {
    if (doc["fan"].is<bool>())  fanState = doc["fan"];
    if (doc["mist"].is<bool>()) mistState = doc["mist"];
  }

  applyOutputs();
  updateOled("API Control OK!");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleFileRequest() {
  String path = server.uri();
  if (path.endsWith("/")) path += "index.html";

  if (LittleFS.exists(path)) {
    String contentType = path.endsWith(".css") ? "text/css" : "text/html; charset=utf-8";
    File file = LittleFS.open(path, "r");
    server.streamFile(file, contentType);
    file.close();
    return;
  }

  if (server.uri() == "/") {
    server.send_P(200, "text/html; charset=utf-8", EMBEDDED_DASHBOARD_HTML);
    return;
  }
  server.send(404, "text/plain", "404 Not Found");
}

void setup() {
  Serial.begin(115200);
  pinMode(FAN_RELAY_PIN, OUTPUT);
  pinMode(MIST_RELAY_PIN, OUTPUT);
  pinMode(STATUS_LED_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  applyOutputs();

  dht.begin();
  Wire.begin(21, 22);
  if (display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    oledAvailable = true;
    updateOled("Connecting WiFi...");
  }

  Serial.print("[WiFi] Connecting to Wokwi-GUEST");
  WiFi.begin(ssid, password, 6);
  while (WiFi.status() != WL_CONNECTED) {
    delay(250);
    Serial.print(".");
  }
  Serial.println("\n[WiFi] Connected! IP: " + WiFi.localIP().toString());
  Serial.println("[DASHBOARD] Open http://localhost:8180 in your browser!");

  LittleFS.begin(true);

  server.on("/api/dashboard", HTTP_GET, handleDashboard);
  server.on("/api/control", HTTP_POST, handleControl);
  server.on("/api/dashboard", HTTP_OPTIONS, []() { sendCors(); server.send(204); });
  server.on("/api/control", HTTP_OPTIONS, []() { sendCors(); server.send(204); });
  server.onNotFound(handleFileRequest);
  server.begin();

  updateOled("Ready :8180");
}

void loop() {
  server.handleClient();

  // SW1 Button (GPIO 0) toggles AUTO / MANUAL mode
  static bool lastBtn = HIGH;
  static unsigned long lastDebounce = 0;
  bool reading = digitalRead(BUTTON_PIN);
  if (reading != lastBtn) lastDebounce = millis();
  if ((millis() - lastDebounce) > 50 && reading == LOW && lastBtn == HIGH) {
    autoMode = !autoMode;
    Serial.printf("[SW1] Mode changed -> %s\n", autoMode ? "AUTO" : "MANUAL");
    updateOled(autoMode ? "Mode: AUTO" : "Mode: MANUAL");
  }
  lastBtn = reading;

  // Sensor Polling & Hysteresis Control (Non-blocking every 2s)
  static unsigned long lastRead = 0;
  if (millis() - lastRead >= 2000) {
    lastRead = millis();
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    vrRaw = analogRead(VR_PIN);
    vrPercent = (vrRaw / 4095.0) * 100.0;

    // TODO: นักศึกษาสามารถปรับปรุงเงื่อนไข Hysteresis & Fail-Safe เพิ่มเติมตรงนี้
    if (isnan(t) || isnan(h)) {
      fanState = false;
      mistState = false;
      applyOutputs();
      updateOled("SENSOR ERROR!");
      return;
    }

    temperature = t;
    humidity = h;

    if (autoMode) {
      if (temperature >= tempThreshold) fanState = true;
      else if (temperature <= tempThreshold - 0.5) fanState = false;

      if (humidity <= humThreshold) mistState = true;
      else if (humidity >= humThreshold + 5.0) mistState = false;

      applyOutputs();
    }

    Serial.printf("[STATUS] T:%.1fC | H:%.1f%% | VR:%.0f%% | Mode:%s | Fan:%s | Mist:%s\n",
      temperature, humidity, vrPercent, autoMode ? "AUTO" : "MAN",
      fanState ? "ON" : "OFF", mistState ? "ON" : "OFF");
    updateOled();
  }
  delay(1);
}
